// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspRenderer3D.h"

#include "GuContext.h"
#include "PspTextureCache.h"
#include "PspVideo.h"

#include <pspgu.h>
#include <pspkernel.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <new>
#include <cstring>
#include <vector>

namespace psp {

namespace {

using platform::Blend3D;
using platform::Vertex3D;

constexpr int kVertexFormat =
    GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D;
constexpr int kBackgroundFormat = GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D;

static_assert(sizeof(Vertex3D) == 24, "Vertex3D must match the GE vertex layout");

// Clipping adds at most one vertex per plane.
constexpr int kMaxVertices = 64;

// The scene's polygon vertices, written once as polygons are recorded and
// read by the GE straight from here; what is in it must stay until the GE
// has drawn it (PspVideo waits for the GE when the frame is presented). A
// scene that needs more (Legacy of Rust MAP13's open view: some 20,000)
// starts it again once the GE has drawn what was sent (record).
constexpr int kArenaVertices = 16384;
// (In the scene's memory, after its list: setSceneMemory.)
Vertex3D* g_arena = nullptr;
constexpr std::size_t kSceneMemoryBytes =
    GuContext::kSceneListBytes + sizeof(Vertex3D) * kArenaVertices;
bool g_ownSceneMemory = false;

// The order polygons are sent in within a window: sky masks first (they
// must come before what lies behind them), translucent ones last.
int blendRank(Blend3D blend)
{
    switch (blend) {
    case Blend3D::DepthOnly:
        return 0;
    case Blend3D::Opaque:
        return 1;
    case Blend3D::Masked:
        return 2;
    case Blend3D::Fog:
        return 3;
    case Blend3D::Translucent:
        return 4;
    }
    return 1;
}

struct BackgroundVertex
{
    float u, v;
    float x, y, z;
};

// GE screen coordinates are offset so the 480x272 screen sits in the middle
// of the 4096x4096 drawing space.
constexpr int kOffsetX = 2048 - GuContext::kScreenWidth / 2;
constexpr int kOffsetY = 2048 - GuContext::kScreenHeight / 2;

std::uint32_t lerpColor(std::uint32_t a, std::uint32_t b, float t)
{
    // The same at both ends (most edges: a polygon's corners are often lit
    // alike): each channel would come out as it is, c + 0 * t + 0.5 rounded
    // down. Four float conversions and blends a new vertex saved.
    if (a == b)
        return a;
    std::uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        const float ca = static_cast<float>((a >> shift) & 0xff);
        const float cb = static_cast<float>((b >> shift) & 0xff);
        const auto c = static_cast<std::uint32_t>(ca + (cb - ca) * t + 0.5f);
        out |= (c > 255 ? 255 : c) << shift;
    }
    return out;
}

Vertex3D lerp(const Vertex3D& a, const Vertex3D& b, float t)
{
    return {a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, lerpColor(a.color, b.color, t),
            a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

// Sutherland-Hodgman against one plane; returns the new vertex count.
template <typename Plane>
int clipPolygon(const Plane& p, const Vertex3D* in, int count, Vertex3D* out)
{
    // Each vertex's distance worked out once: an edge's far end is the
    // next edge's near end (the last edge's, the first vertex's).
    auto distance = [&p](const Vertex3D& v) { return p.x * v.x + p.y * v.y + p.z * v.z + p.d; };
    const float first = distance(in[0]);
    float da = first;
    int n = 0;
    for (int i = 0; i < count; ++i) {
        const Vertex3D& a = in[i];
        const bool last = i + 1 == count;
        const Vertex3D& b = in[last ? 0 : i + 1];
        const float db = last ? first : distance(b);
        if (da >= 0)
            out[n++] = a;
        if ((da >= 0) != (db >= 0)) {
            // From the same end whichever way the edge is walked, so the
            // polygons sharing it get the same point (no crack between).
            const bool fromA =
                a.x < b.x || (a.x == b.x && (a.y < b.y || (a.y == b.y && a.z < b.z)));
            out[n++] = fromA ? lerp(a, b, da / (da - db)) : lerp(b, a, db / (db - da));
        }
        da = db;
    }
    return n;
}

// Rearranges an 8-bit image into the GE's swizzled layout (the block layout
// of platform::textureBlockOffset). The GE then fetches a block in one burst
// instead of eight scattered rows, which is markedly faster from main
// memory. (The engine writes most images that way to begin with.)
void swizzle(std::uint8_t* pixels, int width, int rows)
{
    static std::vector<std::uint8_t> linear;
    const std::size_t bytes = static_cast<std::size_t>(width) * rows;
    linear.assign(pixels, pixels + bytes);
    std::uint8_t* out = pixels;
    for (int by = 0; by < rows; by += 8)
        for (int bx = 0; bx < width; bx += 16)
            for (int r = 0; r < 8; ++r, out += 16)
                std::memcpy(out, &linear[static_cast<std::size_t>(by + r) * width + bx], 16);
}

// A texture's rows in memory: whole blocks (a texture shorter than a block
// still occupies one).
int rowsOf(int height)
{
    return (std::max(height, platform::kTextureMinRows) + 7) & ~7;
}

// Room in the scene list for one draw's commands: its state, a texture
// copied into VRAM (PspTextureCache), the draw.
constexpr std::size_t kDrawBytes = 384;

// drawPolygon's plane test and smallest u and v, and its copy with the
// shifts, in MIPS (PolygonTest.S): the same answers and bytes as the C++
// they replace. (Their offsets: the routines'.)
struct PolygonTestJob
{
    const platform::Vertex3D* vertices;
    int count;
    const void* planes;
    unsigned mask;
    float minU, minV;
};
struct CopyShiftedJob
{
    platform::Vertex3D* out;
    const platform::Vertex3D* in;
    int count;
    float shiftU, shiftV;
};
static_assert(sizeof(platform::Vertex3D) == 24 && offsetof(PolygonTestJob, mask) == 12 &&
              offsetof(PolygonTestJob, minU) == 16 && offsetof(PolygonTestJob, minV) == 20 &&
              offsetof(CopyShiftedJob, count) == 8 && offsetof(CopyShiftedJob, shiftU) == 12 &&
              offsetof(CopyShiftedJob, shiftV) == 16);
extern "C" int hw_polygon_test(PolygonTestJob* job);
extern "C" void hw_copy_shifted(const CopyShiftedJob* job);

// floorf without the library call (newlib's works on the bit pattern);
// texture coordinates are far inside the int range.
float floorToWhole(float x)
{
    const auto t = static_cast<float>(static_cast<int>(x));
    return t > x ? t - 1.0f : t;
}

// The data cache's lines of [begin, end) that start inside it, made the
// cache's without being read from memory first (the Allegrex's cache op 24,
// "create dirty exclusive"; what a line held is garbage until written).
// For memory about to be written whole: the vertex arena, written once a
// frame from start to end, each new line read from memory only to be
// overwritten. A line that starts before `begin` may hold data: not touched.
void claimLines(const void* begin, const void* end)
{
    constexpr std::uintptr_t kLine = 64;
    auto line = (reinterpret_cast<std::uintptr_t>(begin) + kLine - 1) & ~(kLine - 1);
    const auto stop = reinterpret_cast<std::uintptr_t>(end);
    for (; line < stop; line += kLine)
        asm volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory");
}

void setIdentity(ScePspFMatrix4& m)
{
    m = {};
    m.x.x = m.y.y = m.z.z = m.w.w = 1;
}

} // namespace

std::size_t PspRenderer3D::sceneMemoryBytes()
{
    if (!g_ownSceneMemory && roomy_ && roomy_()) {
        // (Its own, from the heap, for good: once.)
        void* const memory = ::operator new(kSceneMemoryBytes, std::align_val_t(64), std::nothrow);
        if (memory) {
            setSceneMemory(memory);
            g_ownSceneMemory = true;
        }
    }
    return g_ownSceneMemory ? 0 : kSceneMemoryBytes;
}

void PspRenderer3D::setSceneMemory(void* memory)
{
    if (g_ownSceneMemory)
        return;
    auto& gu = GuContext::instance();
    if (!memory)
        gu.waitScenesDone(); // (the GE may still read the last scene from it)
    gu.setSceneList(memory);
    g_arena =
        memory
            ? reinterpret_cast<Vertex3D*>(static_cast<char*>(memory) + GuContext::kSceneListBytes)
            : nullptr;
}

void PspRenderer3D::beginScene(const platform::Camera3D& camera, int transparentIndex)
{
    auto& gu = GuContext::instance();
    gu.beginSceneList(camera.drawAfterRecording);
    TextureCache::instance().beginScene(camera.vramTextures);
    profile_ = camera.profile;
    if (profile_ && clockCost_ == 0) {
        // What one clock reading adds to a measured stage.
        constexpr int kReadings = 256;
        const std::uint32_t start = sceKernelGetSystemTimeLow();
        for (int i = 0; i < kReadings; ++i)
            lapStart_ = sceKernelGetSystemTimeLow();
        clockCost_ = static_cast<float>(lapStart_ - start) / kReadings;
        char line[80];
        std::snprintf(line, sizeof(line), "PspRenderer3D: profiling, %.2f us per clock reading\n",
                      static_cast<double>(clockCost_));
        platform::system().log(line); // into doom.log
    }
    sceneOpen_ = true;
    listFull_ = false;
    key_ = transparentIndex & 0xff;
    clutCount_ = 0;
    whiteClut_ = nullptr;
    boundStencil_ = -2;
    skyMark_ = 0;
    remap_ = nullptr;
    boundClut_ = nullptr;
    boundPixels_ = nullptr;
    boundTexture_ = nullptr;
    boundBlend_ = -1;
    windowCount_ = 0;
    boundsPlanes_ = kAllPlanes;
    boundsOutside_ = false;
    windowFirst_ = 0;
    arenaUsed_ = 0;

    // The view window, scaled like the indexed frame.
    const PspVideo::Layout l = video_.layout();
    viewX_ = l.x + camera.windowX * l.width / l.srcWidth;
    viewY_ = l.y + camera.windowY * l.height / l.srcHeight;
    viewW_ = camera.windowWidth * l.width / l.srcWidth;
    viewH_ = camera.windowHeight * l.height / l.srcHeight;

    sceGuClearColor(0xff000000);
    sceGuClearDepth(0);
    sceGuClearStencil(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);
    // The stencil (the frame's alpha bits) marks pixels a fog pass has
    // added to since they were last drawn (bindBlend), so a seam that two
    // polygons both cover is not fogged twice.
    sceGuEnable(GU_STENCIL_TEST);

    // pspsdk tracks the scissor switch per list type and only sends
    // sceGuScissor() while it is on: switch it on in this send list too.
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuScissor(viewX_, viewY_, viewW_, viewH_);
    sceGuViewport(kOffsetX + viewX_ + viewW_ / 2, kOffsetY + viewY_ + viewH_ / 2, viewW_, viewH_);
    sceGuDepthRange(65535, 0); // near maps to 65535
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_FALSE);
    sceGuShadeModel(GU_SMOOTH);

    // View: camera looks down -z with y up (Doom: x/y ground plane, z up).
    const float c = std::cos(camera.angle);
    const float s = std::sin(camera.angle);
    // forward f = (c, s, 0), right r = (s, -c, 0)
    ScePspFMatrix4 view{};
    view.x = {s, 0, -c, 0};
    view.y = {-c, 0, -s, 0};
    view.z = {0, 1, 0, 0};
    view.w = {-(s * camera.x - c * camera.y), -camera.z, c * camera.x + s * camera.y, 1};

    const float n = camera.nearZ;
    const float f = camera.farZ;
    ScePspFMatrix4 projection{};
    projection.x = {camera.scaleX, 0, 0, 0};
    projection.y = {0, camera.scaleY, 0, 0};
    projection.z = {0, 0, -(f + n) / (f - n), -1};
    projection.w = {0, 0, -2 * f * n / (f - n), 0};

    ScePspFMatrix4 identity;
    setIdentity(identity);
    sceGuSetMatrix(GU_PROJECTION, &projection);
    sceGuSetMatrix(GU_VIEW, &view);
    sceGuSetMatrix(GU_MODEL, &identity);

    // Frustum planes in world space, slightly widened so clipped edges fall
    // just outside the scissor rectangle.
    constexpr float m = 1.02f;
    const float ex = camera.x, ey = camera.y, ez = camera.z;
    auto plane = [&](float x, float y, float z) {
        return Plane{x, y, z, -(x * ex + y * ey + z * ez)};
    };
    // Near: a little beyond the GE's near plane. The GE drops a whole
    // triangle with a vertex outside its depth range instead of clipping it,
    // and a vertex clipped exactly at the plane can round to just outside
    // (floor tiles under the player vanished at some angles).
    planes_[0] = plane(c, s, 0);
    planes_[0].d -= n * 1.05f;
    planes_[1] = plane(m * c - camera.scaleX * s, m * s + camera.scaleX * c, 0); // right
    planes_[2] = plane(m * c + camera.scaleX * s, m * s - camera.scaleX * c, 0); // left
    planes_[3] = plane(m * c, m * s, -camera.scaleY);                            // top
    planes_[4] = plane(m * c, m * s, camera.scaleY);                             // bottom
    for (std::size_t p = 0; p < planes_.size(); ++p)
        planeSigns_[p] =
            static_cast<std::uint8_t>((planes_[p].x >= 0 ? 1 : 0) | (planes_[p].y >= 0 ? 2 : 0) |
                                      (planes_[p].z >= 0 ? 4 : 0));

    // DRAW DISTANCE: the GE's fog, to black (worked out per vertex by the
    // GE: nothing for the CPU).
    if (camera.fogFar > 0) {
        sceGuFog(camera.fogNear, camera.fogFar, 0x000000);
        sceGuEnable(GU_FOG);
    } else {
        sceGuDisable(GU_FOG);
    }

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuAlphaFunc(GU_GREATER, 0, 0xff);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    video_.setOverlayKey(key_);
}

void PspRenderer3D::setShadeIndex(int index, int opacity)
{
    video_.setOverlayShade(index, opacity);
}

bool PspRenderer3D::reserve(std::size_t bytes)
{
    if (listFull_)
        return false;
    if (!GuContext::instance().ensureSceneSpace(bytes)) {
        listFull_ = true;
        std::printf("PspRenderer3D: display list full, dropping the rest of the scene\n");
        return false;
    }
    return true;
}

const std::uint32_t* PspRenderer3D::clutFor(const std::uint8_t* remap)
{
    for (int i = 0; i < clutCount_; ++i)
        if (cluts_[i].remap == remap)
            return cluts_[i].entries;
    if (clutCount_ == static_cast<int>(cluts_.size()) || !reserve(1024))
        return clutCount_ ? cluts_[0].entries : nullptr;

    auto* entries = static_cast<std::uint32_t*>(GuContext::instance().allocate(256 * 4));
    if (!entries)
        return nullptr;
    const std::uint32_t* palette = video_.palette();
    for (int i = 0; i < 256; ++i)
        entries[i] = palette[remap ? remap[i] : i];
    entries[key_] &= 0x00ffffffu; // transparent in masked textures
    cluts_[clutCount_++] = {remap, entries};
    return entries;
}

const std::uint32_t* PspRenderer3D::whiteClut()
{
    if (whiteClut_ || !reserve(1024))
        return whiteClut_;
    auto* entries = static_cast<std::uint32_t*>(GuContext::instance().allocate(256 * 4));
    if (!entries)
        return nullptr;
    for (int i = 0; i < 256; ++i)
        entries[i] = 0xffffffffu;
    entries[key_] = 0x00ffffffu;
    whiteClut_ = entries;
    return entries;
}

void PspRenderer3D::setRemap(const std::uint8_t* remap)
{
    remap_ = remap;
}

void PspRenderer3D::bindTexture(const std::uint8_t* pixels, int width, int height,
                                const std::uint32_t* clut)
{
    if (clut && clut != boundClut_) {
        sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
        sceGuClutLoad(256 / 8, clut);
        boundClut_ = clut;
    }
    if (pixels == boundPixels_)
        return;
    boundPixels_ = pixels;
    // (A texture this scene drew with stays where it is all scene.)
    const TextureCache::Place place = TextureCache::instance().place(pixels, width, rowsOf(height));
    if (place.address != boundTexture_ || place.copied) {
        sceGuTexMode(GU_PSM_T8, 0, 0, GU_TRUE); // swizzled (textureWritten)
        sceGuTexImage(0, width, height, width, place.address);
        sceGuTexFlush();
        boundTexture_ = place.address;
    }
}

void PspRenderer3D::bindBlend(Blend3D blend)
{
    const int b = static_cast<int>(blend);
    if (b == boundBlend_)
        return;
    boundBlend_ = b;
    const bool masked =
        blend == Blend3D::Masked || blend == Blend3D::Translucent || blend == Blend3D::Fog;
    if (masked)
        sceGuEnable(GU_ALPHA_TEST);
    else
        sceGuDisable(GU_ALPHA_TEST);
    if (blend == Blend3D::Translucent) {
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        sceGuEnable(GU_BLEND);
    } else if (blend == Blend3D::Fog) {
        sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffffffu, 0xffffffffu);
        sceGuEnable(GU_BLEND);
    } else
        sceGuDisable(GU_BLEND);
    // sceGuDepthMask(GU_TRUE) disables depth writes.
    sceGuDepthMask(blend == Blend3D::Translucent || blend == Blend3D::Fog ? GU_TRUE : GU_FALSE);
    // (Depth-only: no colour, but the stencil, in the alpha bits, is kept
    // writable for sky marks.)
    sceGuPixelMask(blend == Blend3D::DepthOnly ? 0x00ffffffu : 0u);
    if (blend == Blend3D::DepthOnly)
        sceGuDisable(GU_TEXTURE_2D);
    else
        sceGuEnable(GU_TEXTURE_2D);
}

// Pixels drawn take the stencil value `state` (a sky mark, in the high
// bits; 0 clears the mark of what is drawn over a sky), except fog, which
// is drawn only where the stencil is 0 and counts up (once a pixel).
void PspRenderer3D::bindStencil(int state)
{
    if (state == boundStencil_)
        return;
    boundStencil_ = state;
    if (state == kFogStencil) {
        sceGuStencilFunc(GU_EQUAL, 0, 0xff);
        sceGuStencilOp(GU_KEEP, GU_KEEP, GU_INCR);
    } else {
        sceGuStencilFunc(GU_ALWAYS, state << 4, 0xff);
        sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
    }
}

void PspRenderer3D::drawBackground(const platform::Texture3D& texture,
                                   const platform::BackgroundStop* stops, int count, float v0,
                                   float v1, bool masked, int mark)
{
    if (!sceneOpen_ || !texture.pixels || count < 2)
        return;
    flushWindow();
    if (!reserve(kDrawBytes))
        return;
    bindBlend(masked ? Blend3D::Masked : Blend3D::Opaque);
    if (mark > 0) {
        // Only where that sky's surfaces still show; the stencil is kept.
        sceGuStencilFunc(GU_EQUAL, (mark & 15) << 4, 0xff);
        sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
        boundStencil_ = -2;
    } else
        bindStencil(0);
    bindTexture(texture.pixels, texture.width, texture.height, clutFor(remap_));
    // A sprite (two corners) from each stop to the next.
    const int sprites = count - 1;
    auto* v = static_cast<BackgroundVertex*>(GuContext::instance().allocate(
        static_cast<std::size_t>(2 * sprites) * sizeof(BackgroundVertex)));
    if (!v)
        return;
    // 2D coordinates are texels, not normalised; a stop's x a whole pixel
    // (the two sprites it parts meet there, neither gap nor overlap).
    const auto w = static_cast<float>(texture.width);
    const auto h = static_cast<float>(texture.height);
    auto pixel = [&](float x) {
        return static_cast<float>(viewX_) + std::round(x * static_cast<float>(viewW_));
    };
    for (int i = 0; i < sprites; ++i) {
        v[2 * i] = {stops[i].u * w, v0 * h, pixel(stops[i].x), static_cast<float>(viewY_), 0};
        v[2 * i + 1] = {stops[i + 1].u * w, v1 * h, pixel(stops[i + 1].x),
                        static_cast<float>(viewY_ + viewH_), 0};
    }
    sceGuDisable(GU_DEPTH_TEST);
    // (Masked: the texels' alpha, which the alpha test drops.)
    sceGuTexFunc(GU_TFX_REPLACE, masked ? GU_TCC_RGBA : GU_TCC_RGB);
    sceGuDrawArray(GU_SPRITES, kBackgroundFormat, 2 * sprites, nullptr, v);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuEnable(GU_DEPTH_TEST);
}

void PspRenderer3D::drawPolygon(const platform::Texture3D& texture, Blend3D blend,
                                const Vertex3D* vertices, int count)
{
    if (!sceneOpen_ || count < 3 || count > kMaxVertices - 8)
        return;
    if (blend != Blend3D::DepthOnly && !texture.pixels)
        return;
    const platform::PhaseScope phase(platform::Phase::Test);
    ++stats_.polygons;
    if (boundsOutside_) {
        ++stats_.dropped;
        return;
    }
    if (profile_)
        lapStart_ = sceKernelGetSystemTimeLow();

    // Which frustum planes the polygon crosses: most polygons lie entirely
    // inside (drawn as they are) or entirely outside one plane (dropped).
    // Planes the bounds lie entirely inside need no test. And the smallest
    // u and v: textures repeat, so shifting by whole repeats is exact, and
    // keeps texture coordinates small (the GE interpolates them in limited-
    // precision fixed point, divided by depth: floors far from the map
    // origin, u = x / 64, overflowed it near the camera, dropping polygons).
    static_assert(sizeof(Plane) == 16 && sizeof(planes_) == 5 * sizeof(Plane));
    PolygonTestJob job{vertices, count, planes_.data(), boundsPlanes_, 0.0f, 0.0f};
    const int tested = hw_polygon_test(&job);
    if (tested < 0) {
        ++stats_.dropped;
        lap(stats_.testMicros, testLaps_);
        return;
    }
    const unsigned crossing = static_cast<unsigned>(tested);
    const float minU = job.minU;
    const float minV = job.minV;
    const float shiftU = floorToWhole(minU);
    const float shiftV = floorToWhole(minV);
    lap(stats_.testMicros, testLaps_);

    platform::setPhase(platform::Phase::Emit);
    if (!crossing) {
        // Inside the view (most polygons): as they are.
        if (Vertex3D* v = record(texture, blend, count)) {
            const CopyShiftedJob copy{v, vertices, count, shiftU, shiftV};
            hw_copy_shifted(&copy);
        }
        lap(stats_.emitMicros, emitLaps_);
        if (blend == Blend3D::Translucent)
            flushWindow(); // blended in the order given
        return;
    }
    ++stats_.clipped;
    platform::setPhase(platform::Phase::Clip);

    // Clip against the planes it crosses, ping-ponging between two buffers.
    Vertex3D bufA[kMaxVertices];
    Vertex3D bufB[kMaxVertices];
    for (int i = 0; i < count; ++i) {
        bufB[i] = vertices[i];
        bufB[i].u -= shiftU;
        bufB[i].v -= shiftV;
    }
    const Vertex3D* in = bufB;
    Vertex3D* out = bufA;
    int n = count;
    for (std::size_t p = 0; p < planes_.size(); ++p) {
        if (!(crossing & (1u << p)))
            continue;
        n = clipPolygon(planes_[p], in, n, out);
        if (n < 3) {
            lap(stats_.clipMicros, clipLaps_);
            return;
        }
        in = out;
        out = out == bufA ? bufB : bufA;
    }
    lap(stats_.clipMicros, clipLaps_);
    platform::setPhase(platform::Phase::Emit);
    if (Vertex3D* v = record(texture, blend, n))
        std::copy(in, in + n, v);
    lap(stats_.emitMicros, emitLaps_);
    if (blend == Blend3D::Translucent)
        flushWindow();
}

void PspRenderer3D::setBounds(const platform::Bounds3D* bounds)
{
    boundsPlanes_ = kAllPlanes;
    boundsOutside_ = false;
    if (!sceneOpen_ || !bounds)
        return;
    if (profile_)
        lapStart_ = sceKernelGetSystemTimeLow();
    // Per plane, the box's nearest and farthest corners: the farthest
    // outside drops everything, the nearest inside means no test needed.
    // (The plane's signs say which product is the larger, as std::max of
    // the two said: a product grows with its factor when the other is not
    // negative. Two zeros, either sign, add up alike.)
    unsigned crossing = 0;
    for (std::size_t p = 0; p < planes_.size(); ++p) {
        const Plane& pl = planes_[p];
        const unsigned sign = planeSigns_[p];
        const float xs = pl.x * bounds->minX, xl = pl.x * bounds->maxX;
        const float ys = pl.y * bounds->minY, yl = pl.y * bounds->maxY;
        const float zs = pl.z * bounds->minZ, zl = pl.z * bounds->maxZ;
        const float most =
            ((sign & 1) ? xl : xs) + ((sign & 2) ? yl : ys) + ((sign & 4) ? zl : zs) + pl.d;
        if (most < 0) {
            boundsOutside_ = true;
            break;
        }
        const float least =
            ((sign & 1) ? xs : xl) + ((sign & 2) ? ys : yl) + ((sign & 4) ? zs : zl) + pl.d;
        if (least < 0)
            crossing |= 1u << p;
    }
    boundsPlanes_ = crossing;
    lap(stats_.testMicros, testLaps_);
}

void PspRenderer3D::lap(std::uint32_t& micros, int& laps)
{
    if (!profile_)
        return;
    const std::uint32_t now = sceKernelGetSystemTimeLow();
    micros += now - lapStart_;
    ++laps;
    lapStart_ = now;
}

Vertex3D* PspRenderer3D::record(const platform::Texture3D& texture, Blend3D blend, int count)
{
    if (windowCount_ == kWindowDraws || arenaUsed_ + count > kArenaVertices)
        flushWindow();
    if (arenaUsed_ + count > kArenaVertices && GuContext::instance().drainScene()) {
        // Full: the GE has drawn all of it now (it keeps well ahead of the
        // walk), so it is written again from the start. No geometry lost,
        // no more memory.
        arenaUsed_ = 0;
        windowFirst_ = 0;
    }
    if (arenaUsed_ + count > kArenaVertices) {
        if (!listFull_)
            std::printf("PspRenderer3D: vertex arena full, dropping the rest of the scene\n");
        listFull_ = true;
        return nullptr;
    }
    const std::uint32_t* clut = blend == Blend3D::DepthOnly ? nullptr
                                : blend == Blend3D::Fog     ? whiteClut()
                                                            : clutFor(remap_);
    window_[windowCount_++] = {texture.pixels,
                               texture.width,
                               texture.height,
                               clut,
                               static_cast<std::uint8_t>(blend),
                               blend == Blend3D::DepthOnly ? skyMark_ : std::uint8_t{0},
                               arenaUsed_,
                               count};
    Vertex3D* v = &g_arena[arenaUsed_];
    // (Nothing after arenaUsed_ is in use: the lines past it are claimed,
    // not read. The caller writes all `count`.)
    claimLines(v, v + count);
    arenaUsed_ += count;
    stats_.vertices += count;
    return v;
}

// Sends the recorded polygons grouped by state: each texture, CLUT and
// blend is set once per window instead of at almost every polygon (walls,
// floors and sprites alternate as the BSP is walked), which cost the CPU
// commands and the GE texture cache flushes. Windows keep the GE drawing
// while the CPU walks on.
void PspRenderer3D::flushWindow()
{
    if (windowCount_ == 0)
        return;
    const platform::PhaseScope phase(platform::Phase::Send);
    const std::uint32_t start = profile_ ? sceKernelGetSystemTimeLow() : 0;
    // The GE reads the vertices from memory. (Written through the cache:
    // the uncached mirror was tried, and on the PSP it was slower.)
    sceKernelDcacheWritebackRange(
        &g_arena[windowFirst_],
        static_cast<unsigned>((arenaUsed_ - windowFirst_) * static_cast<int>(sizeof(Vertex3D))));

    // The order: by blend (blendRank), then texture, then CLUT, the order
    // recorded kept among equals (a stable sort: any gives the same order).
    // Keys worked out once; a merge sort without allocations.
    struct Key
    {
        std::uintptr_t pixels, clut;
        int rank;
    };
    std::array<Key, kWindowDraws> keys;
    std::array<std::uint16_t, kWindowDraws> order;
    std::array<std::uint16_t, kWindowDraws> scratch;
    for (int i = 0; i < windowCount_; ++i) {
        const Draw& d = window_[i];
        keys[i] = {reinterpret_cast<std::uintptr_t>(d.pixels),
                   reinterpret_cast<std::uintptr_t>(d.clut),
                   blendRank(static_cast<Blend3D>(d.blend))};
        order[i] = static_cast<std::uint16_t>(i);
    }
    auto before = [&keys](int a, int b) {
        const Key& x = keys[a];
        const Key& y = keys[b];
        if (x.rank != y.rank)
            return x.rank < y.rank;
        if (x.pixels != y.pixels)
            return x.pixels < y.pixels;
        return x.clut < y.clut;
    };
    std::uint16_t* from = order.data();
    std::uint16_t* to = scratch.data();
    for (int width = 1; width < windowCount_; width *= 2) {
        for (int lo = 0; lo < windowCount_; lo += 2 * width) {
            const int mid = std::min(lo + width, windowCount_);
            const int hi = std::min(lo + 2 * width, windowCount_);
            int a = lo, b = mid, out = lo;
            while (a < mid && b < hi)
                to[out++] = before(from[b], from[a]) ? from[b++] : from[a++]; // ties: the left
            while (a < mid)
                to[out++] = from[a++];
            while (b < hi)
                to[out++] = from[b++];
        }
        std::swap(from, to);
    }

    // Polygons drawn alike (blend, stencil, texture, CLUT), next to each
    // other now, go to the GE as one indexed triangle list: one draw, its
    // state set once, in place of one per polygon. The same triangles in the
    // same order as their fans, so the same pixels. (A polygon on its own:
    // its fan, as it is.)
    auto alike = [](const Draw& x, const Draw& y) {
        return x.blend == y.blend && x.mark == y.mark && x.pixels == y.pixels && x.clut == y.clut;
    };
    for (int i = 0; i < windowCount_;) {
        const Draw& d = window_[from[i]];
        int j = i + 1;
        int triangles = d.count - 2;
        while (j < windowCount_ && alike(d, window_[from[j]])) {
            triangles += window_[from[j]].count - 2;
            ++j;
        }
        const bool batch = j - i > 1;
        const std::size_t indexBytes =
            batch ? (static_cast<std::size_t>(3 * triangles) * sizeof(std::uint16_t) + 15) & ~15u
                  : 0;
        if (!reserve(kDrawBytes + indexBytes))
            break;
        const auto blend = static_cast<Blend3D>(d.blend);
        bindBlend(blend);
        bindStencil(blend == Blend3D::Fog ? kFogStencil : d.mark);
        if (blend != Blend3D::DepthOnly)
            bindTexture(d.pixels, d.width, d.height, d.clut);
        if (!batch) {
            sceGuDrawArray(GU_TRIANGLE_FAN, kVertexFormat, d.count, nullptr, &g_arena[d.first]);
            i = j;
            continue;
        }
        auto* indices = static_cast<std::uint16_t*>(GuContext::instance().allocate(indexBytes));
        if (!indices)
            break;
        // (Vertices from the window's first: a window's fit in 16 bits.)
        int n = 0;
        for (int k = i; k < j; ++k) {
            const Draw& e = window_[from[k]];
            const int base = e.first - windowFirst_;
            for (int t = 1; t + 1 < e.count; ++t) {
                indices[n++] = static_cast<std::uint16_t>(base);
                indices[n++] = static_cast<std::uint16_t>(base + t);
                indices[n++] = static_cast<std::uint16_t>(base + t + 1);
            }
        }
        sceGuDrawArray(GU_TRIANGLES, kVertexFormat | GU_INDEX_16BIT, n, indices,
                       &g_arena[windowFirst_]);
        ++stats_.batches;
        i = j;
    }
    windowCount_ = 0;
    windowFirst_ = arenaUsed_;
    if (profile_) {
        const std::uint32_t took = sceKernelGetSystemTimeLow() - start;
        stats_.sendMicros += took;
        ++sendLaps_;
        // (Not in the stage that called this, whose lap is running.)
        lapStart_ += took;
    }
}

void PspRenderer3D::endScene()
{
    if (!sceneOpen_)
        return;
    flushWindow();
    sceneOpen_ = false;
    // Back to the 2D state PspVideo expects for the overlay.
    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_TRUE);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_FOG);
    sceGuPixelMask(0);
    sceGuShadeModel(GU_FLAT);
    sceGuScissor(0, 0, GuContext::kScreenWidth, GuContext::kScreenHeight); // the HUD's
    sceGuViewport(2048, 2048, GuContext::kScreenWidth, GuContext::kScreenHeight);
    GuContext::instance().endSceneList();
}

platform::Renderer3D::Stats PspRenderer3D::takeStats()
{
    Stats stats = stats_;
    // Each lap included one clock reading.
    auto net = [this](std::uint32_t micros, int laps) {
        const float cost = clockCost_ * static_cast<float>(laps);
        return micros > cost ? static_cast<std::uint32_t>(static_cast<float>(micros) - cost) : 0u;
    };
    stats.testMicros = net(stats.testMicros, testLaps_);
    stats.clipMicros = net(stats.clipMicros, clipLaps_);
    stats.emitMicros = net(stats.emitMicros, emitLaps_);
    const TextureCache::Stats vram = TextureCache::instance().takeStats();
    stats.vramHits = vram.hits;
    stats.vramCopies = vram.copies;
    stats.vramMisses = vram.misses;
    stats.vramCopiedBytes = vram.copiedBytes;
    stats.vramHeldBytes = vram.heldBytes;
    testLaps_ = clipLaps_ = emitLaps_ = 0;
    stats_ = {};
    return stats;
}

void PspRenderer3D::textureWritten(const platform::Texture3D& texture, bool inBlocks)
{
    const int rows = rowsOf(texture.height);
    auto* pixels = const_cast<std::uint8_t*>(texture.pixels); // the backend's now
    if (!inBlocks)
        swizzle(pixels, texture.width, rows);
    sceKernelDcacheWritebackRange(pixels, static_cast<unsigned>(texture.width * rows));
    // A copy in VRAM is of what was there before.
    TextureCache::instance().forget(pixels);
    if (pixels == boundPixels_)
        boundPixels_ = nullptr;
}

} // namespace psp
