// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hardware rendering of the 3D view: visibility, geometry, lighting and
// texture conversion for platform::Renderer3D. See r_hw.h.
//
#include "game/d_cache.h"
#include "render/r_hw.h"
#include "sys/i_busy.h"
#include "render/r_boom.h"

#include "core/doomstat.h"
#include "core/m_argv.h"
#include "core/m_bbox.h"
#include "core/z_zone.h"
#include "game/d_synclog.h"
#include "platform/Platform.h"
#include "game/d_perf.h"
#include "render/r_draw.h"
#include "render/r_local.h"
#include "render/r_sky.h"
#include "render/v_video.h"
#include "sys/i_video.h"
#include "wad/w_wad.h"
#include "render/r_internal.h"
#include "render/r_interp.h"
#include "game/m_settings.h"
#include "game/g_mapinfo.h"
#include "game/g_session.h"
#include "play/p_spec.h"
#include "play/p_play.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <new>
#include <string>
#include <type_traits>
#include <vector>

namespace engine {

namespace {

using platform::Blend3D;
using platform::Texture3D;
using platform::Vertex3D;

float toFloat(fixed_t v)
{
    return static_cast<float>(v) / FRACUNIT;
}

int nextPowerOfTwo(int v)
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

// Large polygons are split on this grid (and long walls into pieces this
// long) so per-vertex lighting can follow Doom's distance falloff.
constexpr float kLightGrid = 256.0f;
constexpr float kFineGrid = 64.0f; // HW TEST: fine floors
// A level's images are prepared as it loads while the zone keeps this much
// free or cached: room for the level's play and the images each frame
// locks.
constexpr int kPrepareRoom = 4 * 1024 * 1024;

// HW TEST setting (video_hw_test): diagnostics for problems seen only on
// real hardware, each switching one suspect off.
enum class HwTest
{
    Off,
    FineFloors,  // floors and ceilings in 64-unit tiles
    PlainFloors, // floors and ceilings untextured (no texture coordinates)
    NoOcclusion, // hidden-surface culling off
    NoDraw,      // the scene is built but not sent (measures the CPU side)
    NoSkyMask,   // sky floors and ceilings not drawn (they only write depth)
    GeAfter,     // the hardware draws only once the scene is recorded
    Profile,     // the renderer times its stages (perf hw log line)
};

HwTest hwTest()
{
    return static_cast<HwTest>(std::clamp(M_HwTest(), 0, 7));
}

float g_grid = kLightGrid; // grid the level geometry was built with

// Receives the scene in NoDraw mode.
class NullRenderer3D final : public platform::Renderer3D
{
public:
    void beginScene(const platform::Camera3D&, int) override {}
    void setRemap(const std::uint8_t*) override {}
    void drawBackground(const Texture3D&, float, float, float, float, bool, int) override {}
    void drawPolygon(const Texture3D&, Blend3D, const Vertex3D*, int) override {}
    void endScene() override {}
    void textureWritten(const Texture3D&, bool) override {}
};
NullRenderer3D g_nullRenderer;

// PlainFloors: one flat colour.
alignas(64) byte g_plainPixels[16 * 16];
bool g_plainWritten = false;

constexpr int kMaxPolygonVertices = 48;


// ---------------------------------------------------------------------------
// Transparent index
// ---------------------------------------------------------------------------
//
// One palette index is reserved as "transparent": it marks the holes in
// masked textures and the view window of the HUD frame. It is the index
// whose colour has the nearest twin in the palette; wherever it would be
// drawn as a real colour (texels, HUD patches, weapon sprites) the twin is
// used instead, which looks the same.

int g_key = 0;
// A second reserved index, as the key: in the HUD frame it darkens the
// scene behind (the partial-invisibility weapon, R_DrawShadeColumn).
int g_shade = 1;
byte g_keyRemap[256]; // identity, except key -> twin and shade -> its twin
int g_black = 0;      // darkest palette index

// The weapon was drawn with the shade this frame.
bool g_shadeDrawn = false;

// The indexed frame's view window holds the key (a scene was drawn).
bool g_frameHasScene = false;
// Levels loaded so far, and the one the last scene showed.
int g_levelLoads = 0;
int g_sceneLevel = -1;

// Offsets in `colormaps` holding the key or the shade, and which.
std::vector<std::pair<int, byte>> g_colormapKeyEntries;
bool g_hudPrepared = false;

void chooseTransparentIndex()
{
    const auto* pal = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    // The index whose colour has the nearest twin, leaving out `taken`.
    auto nearestPair = [pal](const std::vector<int>& taken, int& index, int& twin) {
        auto isTaken = [&taken](int i) {
            return std::find(taken.begin(), taken.end(), i) != taken.end();
        };
        long bestDistance = LONG_MAX;
        for (int i = 0; i < 256; ++i) {
            if (isTaken(i))
                continue;
            for (int j = 0; j < 256; ++j) {
                if (i == j || isTaken(j))
                    continue;
                const long dr = pal[i * 3] - pal[j * 3];
                const long dg = pal[i * 3 + 1] - pal[j * 3 + 1];
                const long db = pal[i * 3 + 2] - pal[j * 3 + 2];
                const long d = dr * dr + dg * dg + db * db;
                if (d < bestDistance) {
                    bestDistance = d;
                    index = i;
                    twin = j;
                }
            }
        }
    };
    int key = 0;
    int twin = 1;
    nearestPair({}, key, twin);
    int shade = 2;
    int shadeTwin = 3;
    nearestPair({key, twin}, shade, shadeTwin);
    g_key = key;
    g_shade = shade;
    int darkest = INT_MAX;
    for (int i = 0; i < 256; ++i) {
        const int sum = pal[i * 3] + pal[i * 3 + 1] + pal[i * 3 + 2];
        if (sum < darkest && i != key && i != shade) {
            darkest = sum;
            g_black = i;
        }
    }
    for (int i = 0; i < 256; ++i)
        g_keyRemap[i] = static_cast<byte>(i);
    g_keyRemap[key] = static_cast<byte>(twin);
    g_keyRemap[shade] = static_cast<byte>(shadeTwin);

    g_colormapKeyEntries.clear();
    const int length = W_LumpLength(W_GetNumForName("COLORMAP"));
    for (int i = 0; i < length; ++i)
        if (R_Data().colormaps[i] == key || R_Data().colormaps[i] == shade)
            g_colormapKeyEntries.emplace_back(i, R_Data().colormaps[i]);
}

// The weapon sprites are drawn through the colormaps; patching their key
// entries keeps the key out of the HUD frame.
void prepareHud(bool hardware)
{
    if (hardware == g_hudPrepared)
        return;
    g_hudPrepared = hardware;
    for (const auto& [offset, index] : g_colormapKeyEntries)
        R_Data().colormaps[offset] = hardware ? g_keyRemap[index] : index;
    V_SetPatchRemap(hardware ? g_keyRemap : nullptr);
}

// ---------------------------------------------------------------------------
// Texture cache
// ---------------------------------------------------------------------------
//
// Converted images live in the zone as purgable blocks. Every image a scene
// uses is made static until the frame has been presented (the hardware
// reads it then), and becomes purgable again at the start of the next
// frame; a purged image is converted again when next needed.

struct CachedImage
{
    byte* block = nullptr; // zone block; the zone clears it when purged
    Texture3D texture;     // power-of-two image inside `block`
    int width = 0;         // meaningful texels
    int height = 0;
    int lockedScene = -1;
    bool changed = false; // its texture's pixels changed: convert again in place
};

std::vector<CachedImage> g_walls;
std::vector<CachedImage> g_flats;
std::vector<CachedImage> g_sprites;
std::vector<CachedImage*> g_locked;
int g_scene = 0;

byte* allocateImage(CachedImage& image, int width, int height)
{
    const int rows = std::max(height, platform::kTextureMinRows);
    Z_NewArray<byte>(static_cast<std::size_t>(width) * rows + 15, PU_STATIC, &image.block);
    const auto address = reinterpret_cast<std::uintptr_t>(image.block);
    byte* pixels = image.block + ((16 - (address & 15)) & 15);
    image.texture = {pixels, width, height};
    image.lockedScene = g_scene;
    g_locked.push_back(&image);
    return pixels;
}

// True: images are written in the block layout the graphics hardware reads
// (platform::textureBlockOffset), saving the backend a pass rearranging them.
bool inBlocks()
{
    return platform::renderer3d()->textureBlocks();
}

// Where texel (x, y) of an image `width` wide is, in the layout written.
std::size_t texelAt(int x, int y, int width, bool blocks)
{
    return blocks ? platform::textureBlockOffset(x, y, width)
                  : static_cast<std::size_t>(y) * width + x;
}

// Fills the image with the transparent key: every row the backend may read.
void clearImage(byte* pixels, int width, int height)
{
    const int rows = std::max(height, platform::kTextureMinRows);
    std::memset(pixels, g_key, static_cast<std::size_t>(width) * rows);
}

void finishImage(CachedImage& image, int width, int height, bool blocks)
{
    image.width = width;
    image.height = height;
    platform::renderer3d()->textureWritten(image.texture, blocks);
}

// True when the image is built; locks it for this scene.
bool useImage(CachedImage& image)
{
    if (!image.block)
        return false;
    if (image.lockedScene != g_scene) {
        Z_ChangeTag(image.block, PU_STATIC);
        image.lockedScene = g_scene;
        g_locked.push_back(&image);
    }
    return true;
}

void unlockImages()
{
    for (CachedImage* image : g_locked)
        if (image->block)
            Z_ChangeTag(image->block, PU_CACHE);
    g_locked.clear();
}

// Draws a patch column's posts into a column of `height` bytes.
void drawPosts(const post_t* post, byte* column, int height)
{
    for (; !post->isEnd(); post = post->next()) {
        const byte* src = post->pixels();
        const int top = post->topdelta;
        const int end = std::min<int>(top + post->length, height);
        for (int y = top; y < end; ++y)
            column[y] = g_keyRemap[src[y - top]];
    }
}

// Fills an image's first `width` columns, rows 0 to `height`, from columns
// drawn one at a time by fill(x, column) into a column of `height` bytes
// (the transparent key where it draws nothing). Doom's pictures are made of
// columns, the image is rows: written a column at a time, an image wider
// than a few dozen pixels has each pixel's write miss the PSP's data cache
// (some 60 cycles each, most of a level's images' time). So 16 columns are
// drawn into a strip, small enough to stay in the cache, then copied out a
// row of 16 at a time (in the block layout, a block's row: x0 is a multiple
// of 16).
template <typename Fill>
void fillColumns(byte* pixels, int stride, int width, int height, bool blocks, Fill&& fill)
{
    constexpr int kStrip = 16;
    static std::vector<byte> strip;
    strip.resize(static_cast<std::size_t>(kStrip) * height);
    for (int x0 = 0; x0 < width; x0 += kStrip) {
        const int n = std::min(kStrip, width - x0);
        for (int c = 0; c < n; ++c) {
            byte* column = &strip[static_cast<std::size_t>(c) * height];
            std::memset(column, g_key, static_cast<std::size_t>(height));
            fill(x0 + c, column);
        }
        for (int y = 0; y < height; ++y) {
            byte* row = pixels + texelAt(x0, y, stride, blocks);
            const byte* from = &strip[static_cast<std::size_t>(y)];
            for (int c = 0; c < n; ++c)
                row[c] = from[static_cast<std::size_t>(c) * height];
        }
    }
}

const CachedImage* wallImage(int tex)
{
    CachedImage& image = g_walls[tex];
    const bool built = useImage(image);
    if (built && !image.changed)
        return &image;

    const int w = R_TextureWrapWidth(tex);
    const int h = std::max(1, R_TextureHeight(tex));
    const int tw = std::max(16, w);
    const int th = nextPowerOfTwo(h);
    // A changed texture (a fire sky) is converted into its image's own
    // block: the hardware may still be drawing the last frame from it.
    byte* pixels = built ? const_cast<byte*>(image.texture.pixels) : allocateImage(image, tw, th);
    image.changed = false;
    const bool blocks = inBlocks();
    clearImage(pixels, tw, th);
    fillColumns(pixels, tw, w, h, blocks, [tex, h](int x, byte* column) {
        if (const column_t* posts = R_GetColumnPosts(tex, x)) {
            drawPosts(posts, column, h);
        } else {
            const byte* src = R_GetColumn(tex, x);
            for (int y = 0; y < h; ++y)
                column[y] = g_keyRemap[src[y]];
        }
    });
    // Narrow textures repeat inside the minimum width.
    for (int x = w; x < tw; ++x)
        for (int y = 0; y < h; ++y)
            pixels[texelAt(x, y, tw, blocks)] = pixels[texelAt(x % w, y, tw, blocks)];
    finishImage(image, w, h, blocks);
    return &image;
}

// A sky foreground's image (ID24's SKYDEFS): its palette index 0 is
// see-through (the transparent key).
std::vector<CachedImage> g_skyForegrounds;

const CachedImage* skyForegroundImage(int tex)
{
    CachedImage& image = g_skyForegrounds[static_cast<std::size_t>(tex)];
    if (useImage(image))
        return &image;
    const int w = R_TextureWrapWidth(tex);
    const int h = std::max(1, R_TextureHeight(tex));
    const int tw = std::max(16, w);
    const int th = nextPowerOfTwo(h);
    byte* pixels = allocateImage(image, tw, th);
    const bool blocks = inBlocks();
    clearImage(pixels, tw, th);
    fillColumns(pixels, tw, tw, h, blocks, [tex, w, h](int x, byte* column) {
        const byte* src = R_GetColumn(tex, x % w);
        for (int y = 0; y < h; ++y)
            column[y] = src[y] == 0 ? g_key : g_keyRemap[src[y]];
    });
    finishImage(image, w, h, blocks);
    return &image;
}

const CachedImage* flatImageOf(int flat)
{
    CachedImage& image = g_flats[flat];
    if (useImage(image))
        return &image;
    byte* pixels = allocateImage(image, 64, 64);
    const auto* src = W_CacheLumpNumAs<const byte>(firstflat + flat, PU_CACHE);
    const bool blocks = inBlocks();
    for (int y = 0; y < 64; ++y)
        for (int x0 = 0; x0 < 64; x0 += 16) {
            byte* row = pixels + texelAt(x0, y, 64, blocks);
            const byte* from = src + y * 64 + x0;
            for (int c = 0; c < 16; ++c)
                row[c] = g_keyRemap[from[c]];
        }
    finishImage(image, 64, 64, blocks);
    return &image;
}

const CachedImage* flatImage(int pic)
{
    return flatImageOf(R_Data().flattranslation[pic]);
}

const CachedImage* spriteImage(int lump)
{
    CachedImage& image = g_sprites[lump];
    if (useImage(image))
        return &image;
    // Peek at the size first; the lump may be purged by the allocation.
    const auto* header = W_CacheLumpNumAs<const patch_t>(R_Data().firstspritelump + lump, PU_CACHE);
    const int w = std::max<int>(1, SHORT(header->width));
    const int h = std::max<int>(1, SHORT(header->height));
    const int tw = std::max(16, nextPowerOfTwo(w));
    const int th = nextPowerOfTwo(h);
    byte* pixels = allocateImage(image, tw, th);
    const bool blocks = inBlocks();
    clearImage(pixels, tw, th);
    const auto* patch = W_CacheLumpNumAs<const patch_t>(R_Data().firstspritelump + lump, PU_CACHE);
    fillColumns(pixels, tw, w, h, blocks,
                [patch, h](int x, byte* column) { drawPosts(patch->column(x), column, h); });
    finishImage(image, w, h, blocks);
    return &image;
}

// ---------------------------------------------------------------------------
// Level geometry: a convex polygon per subsector
// ---------------------------------------------------------------------------
//
// A subsector's segs do not close its polygon (the BSP partition lines form
// the other edges), so each polygon is carved from a box around the map by
// the partition lines on the way down the tree, then by its segs.

struct Point
{
    float x, y;
};

struct Piece
{
    int first;
    int count;
};

struct SubsectorGeometry
{
    int firstPiece = 0;
    int pieceCount = 0;
    // Around its floor polygons and its segs (walls), with a unit to spare.
    float minX = 0, minY = 0, maxX = 0, maxY = 0;
};

std::vector<Point> g_points;
std::vector<Piece> g_pieces;
std::vector<SubsectorGeometry> g_subsectorGeometry;
bool g_geometryValid = false;
// The level's geometry did not fit in memory (a big map on a 24 MB PSP):
// the level is drawn in software.
bool g_geometryTooBig = false;

struct DPoint
{
    double x, y;
    float fx = 0, fy = 0; // the same in floats (polygon corners): for quick tests
};
using DPolygon = std::vector<DPoint>;

DPoint corner(double x, double y)
{
    return {x, y, static_cast<float>(x), static_cast<float>(y)};
}

// Whether two corners are one (within a hundredth of a unit both ways).
// The floats rule most pairs out at once (each is within 1/128 of a unit
// of its double, below 65536).
bool sameCorner(const DPoint& p, const DPoint& q)
{
    if (std::fabs(p.fx - q.fx) > 0.05f || std::fabs(p.fy - q.fy) > 0.05f)
        return false;
    return std::fabs(p.x - q.x) < 0.01 && std::fabs(p.y - q.y) < 0.01;
}

// Clips `in` by the line through o along d: `front` gets the part on side
// 0, Doom's front side (R_PointOnSide() == 0, the right of d), `back` the
// part on side 1; either may be null. A corner within a hundredth of a
// unit of the line is on both sides.
//
// The sums are in doubles (floats cannot tell a hundredth of a unit apart
// that far from the origin), and the PSP's FPU has none: each operation
// is a library call. So the work is kept to what decides the result:
// - each corner's side is first told in floats, which settles it unless
//   it is too close to call (the floats' error bound, 16 times over);
// - its exact distance (and the line's length, a square root) only for
//   those, and for both ends of an edge crossing the line;
// - one pass for both sides: their distances are each other's negations,
//   so an edge's crossing point is the same (IEEE negation and division
//   are exact), worked out once;
// - repeated corners are looked for only next to a crossing point: an
//   input's neighbouring corners are already apart (every polygon here is
//   a clip's output, or the level's bounding box);
// - nothing is allocated (the scratch buffers keep their room).
// The result is the same, bit for bit, as working everything out exactly.
void clipPolygon(const DPolygon& in, DPoint o, DPoint d, DPolygon* front, DPolygon* back)
{
    if (front)
        front->clear();
    if (back)
        back->clear();
    // (d's coordinates are differences of fixed-point values: their squares
    // cannot underflow, so a zero length is both being zero.)
    if (d.x == 0 && d.y == 0) {
        if (front)
            *front = in;
        if (back)
            *back = in;
        return;
    }
    constexpr double kEpsilon = 0.01; // map units
    const std::size_t n = in.size();
    static std::vector<double> distance;   // side 1's (side 0's is its negation)
    static std::vector<char> exact;        // distance[i] worked out
    static std::vector<signed char> in0;   // on side 0
    static std::vector<signed char> in1;   // on side 1
    static std::vector<char> crossingDone; // crossing[i]: on edge i -> i + 1
    static std::vector<DPoint> crossing;
    distance.resize(n);
    exact.assign(n, 0);
    in0.resize(n);
    in1.resize(n);
    crossingDone.assign(n, 0);
    crossing.resize(n);
    double length = 0;
    auto exactDistance = [&](std::size_t i) {
        if (!exact[i]) {
            if (length == 0) {
                // Along an axis, the square root of the square is the
                // length itself, exactly (IEEE's are correctly rounded).
                if (d.y == 0)
                    length = std::fabs(d.x);
                else if (d.x == 0)
                    length = std::fabs(d.y);
                else
                    length = std::sqrt(d.x * d.x + d.y * d.y);
            }
            const DPoint& p = in[i];
            distance[i] = ((p.y - o.y) * d.x - (p.x - o.x) * d.y) / length;
            exact[i] = 1;
        }
        return distance[i];
    };

    const auto ox = static_cast<float>(o.x);
    const auto oy = static_cast<float>(o.y);
    const auto dx = static_cast<float>(d.x);
    const auto dy = static_cast<float>(d.y);
    const float flength = std::sqrt(dx * dx + dy * dy);
    const float adx = std::fabs(dx);
    const float ady = std::fabs(dy);
    const auto threshold = static_cast<float>(kEpsilon);
    for (std::size_t i = 0; i < n; ++i) {
        const DPoint& p = in[i];
        const float ex = p.fx - ox;
        const float ey = p.fy - oy;
        const float v = (ey * dx - ex * dy) / flength;
        // How far off the float can be, 16 times over: each coordinate's
        // rounding to float and the subtraction (2^-23 of their size), then
        // each product's, the difference's, the division's and the length's
        // (2^-22 of theirs, and of the result).
        const float errX = (std::fabs(p.fx) + std::fabs(ox)) * (1.0f / 8388608);
        const float errY = (std::fabs(p.fy) + std::fabs(oy)) * (1.0f / 8388608);
        const float bound =
            16.0f * ((errY * adx + errX * ady +
                      (std::fabs(ey) * adx + std::fabs(ex) * ady) * (1.0f / 4194304)) /
                         flength +
                     std::fabs(v) * (1.0f / 4194304));
        // side 1: v >= -epsilon; side 0: -v >= -epsilon.
        if (back) {
            if (v >= -threshold + bound)
                in1[i] = 1;
            else if (v < -threshold - bound)
                in1[i] = 0;
            else
                in1[i] = exactDistance(i) >= -kEpsilon ? 1 : 0;
        }
        if (front) {
            if (v <= threshold - bound)
                in0[i] = 1;
            else if (v > threshold + bound)
                in0[i] = 0;
            else
                in0[i] = -exactDistance(i) >= -kEpsilon ? 1 : 0;
        }
    }

    for (int s = 0; s < 2; ++s) {
        DPolygon* out = s == 0 ? front : back;
        if (!out)
            continue;
        const std::vector<signed char>& inside = s == 0 ? in0 : in1;
        long lastInput = -2; // the input corner last kept (-1: a crossing)
        auto keep = [&](const DPoint& p, long input) {
            const bool neighbour = input >= 0 && lastInput == input - 1;
            if (!neighbour && !out->empty() && sameCorner(p, out->back()))
                return;
            out->push_back(p);
            lastInput = input;
        };
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t next = i + 1 == n ? 0 : i + 1;
            if (inside[i])
                keep(in[i], static_cast<long>(i));
            if (inside[i] != inside[next]) {
                const double va = exactDistance(i);
                const double vb = exactDistance(next);
                if (va != vb) {
                    if (!crossingDone[i]) {
                        const DPoint& a = in[i];
                        const DPoint& b = in[next];
                        const double t = std::clamp(va / (va - vb), 0.0, 1.0);
                        crossing[i] = corner(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
                        crossingDone[i] = 1;
                    }
                    keep(crossing[i], -1);
                }
            }
        }
        while (out->size() > 1 && sameCorner(out->front(), out->back()))
            out->pop_back();
    }
}

void storePiece(const DPolygon& polygon)
{
    if (polygon.size() < 3 || polygon.size() > kMaxPolygonVertices)
        return;
    g_pieces.push_back({static_cast<int>(g_points.size()), static_cast<int>(polygon.size())});
    for (const DPoint& p : polygon)
        g_points.push_back({p.fx, p.fy});
}

// Splits along the light grid on one axis, then hands the parts on.
void splitOnGrid(const DPolygon& polygon, bool alongX)
{
    double lo = 1e30;
    double hi = -1e30;
    for (const DPoint& p : polygon) {
        const double v = alongX ? p.x : p.y;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    // (Scratch per axis: the split along x hands its parts to the one along
    // y, which hands them on to storePiece.)
    static DPolygon scratch[2][3];
    DPolygon& rest = scratch[alongX][0];
    DPolygon& part = scratch[alongX][1];
    DPolygon& remainder = scratch[alongX][2];
    rest = polygon;
    const double grid = g_grid;
    const auto first = static_cast<long>(std::floor(lo / grid)) + 1;
    for (long k = first; k * grid < hi - 0.5; ++k) {
        const double line = static_cast<double>(k) * grid;
        // Line along the other axis; side 1 (left of d) is the lower part.
        const DPoint o = alongX ? DPoint{line, 0} : DPoint{0, line};
        const DPoint d = alongX ? DPoint{0, 1} : DPoint{-1, 0};
        clipPolygon(rest, o, d, &remainder, &part);
        if (part.size() >= 3) {
            if (alongX)
                splitOnGrid(part, false);
            else
                storePiece(part);
        }
        rest.swap(remainder);
        if (rest.size() < 3)
            return;
    }
    if (alongX)
        splitOnGrid(rest, false);
    else
        storePiece(rest);
}

void buildSubsector(int num, const DPolygon& bspPolygon)
{
    I_BusyTick(); // (a big level takes seconds: the wheel turns)
    const subsector_t& sub = P_Level().subsectors[num];
    static DPolygon polygon;
    static DPolygon clipped;
    polygon = bspPolygon;
    for (int i = 0; i < sub.numlines; ++i) {
        const seg_t& seg = P_Level().segs[sub.firstline + i];
        const DPoint o{toFloat(seg.v1->x), toFloat(seg.v1->y)};
        const DPoint d{toFloat(seg.v2->x) - o.x, toFloat(seg.v2->y) - o.y};
        clipPolygon(polygon, o, d, &clipped, nullptr);
        if (clipped.size() < 3)
            break; // degenerate: keep what the BSP gave
        polygon.swap(clipped);
    }
    SubsectorGeometry& geometry = g_subsectorGeometry[num];
    geometry.firstPiece = static_cast<int>(g_pieces.size());
    splitOnGrid(polygon, true);
    geometry.pieceCount = static_cast<int>(g_pieces.size()) - geometry.firstPiece;
}

// Each depth of the tree its own two polygon buffers, kept from node to node
// (a deque: buffers already handed down stay where they are).
std::deque<DPolygon> g_nodePolygons;

void buildNode(int num, const DPolygon& polygon, std::size_t depth = 0)
{
    if (num & NF_SUBSECTOR) {
        buildSubsector(num == -1 ? 0 : num & ~NF_SUBSECTOR, polygon);
        return;
    }
    const node_t& node = P_Level().nodes[num];
    const DPoint o{toFloat(node.x), toFloat(node.y)};
    const DPoint d{toFloat(node.dx), toFloat(node.dy)};
    while (g_nodePolygons.size() <= 2 * depth + 1)
        g_nodePolygons.emplace_back();
    DPolygon* sides[2] = {&g_nodePolygons[2 * depth], &g_nodePolygons[2 * depth + 1]};
    clipPolygon(polygon, o, d, sides[0], sides[1]);
    for (int s = 0; s < 2; ++s) {
        if (sides[s]->size() >= 3)
            buildNode(node.children[s], *sides[s], depth + 1);
        else if (node.children[s] & NF_SUBSECTOR)
            buildSubsector(node.children[s] & ~NF_SUBSECTOR, polygon);
    }
}

// Shared edges. Where a corner of one polygon lies on an edge of another (a
// T-junction), the GE rounds the long edge and the two short ones a little
// differently and single pixels between them are left undrawn: the sky
// showed through as dots along seams. So, once per level, corners closer
// than kWeld become one point, every edge gets the corners that lie on it,
// and each seg records the corners along it, where its walls are split.
constexpr float kWeld = 0.02f; // map units

// Points bucketed in square cells, for finding those near a place. (A
// flat table of cells, each a list through the points in the order added:
// big maps have hundreds of thousands of cells, and a container per cell
// was most of the work on the PSP.)
class PointGrid
{
public:
    PointGrid(const std::vector<Point>& points, float cell) : points_(points), cell_(cell) {}

    void add(int index)
    {
        const Point& p = points_[index];
        if (next_.size() <= static_cast<std::size_t>(index))
            next_.resize(static_cast<std::size_t>(index) + 1, -1);
        next_[index] = -1;
        Cell& c = cell(cellOf(p.x), cellOf(p.y));
        if (c.head < 0)
            c.head = index;
        else
            next_[c.tail] = index;
        c.tail = index;
    }

    // Calls f(index) for the points in the cells overlapping the rectangle
    // (row by row, each cell's in the order added).
    template <typename F>
    void query(float x0, float y0, float x1, float y1, F f) const
    {
        if (used_ == 0)
            return;
        for (long cy = cellOf(y0); cy <= cellOf(y1); ++cy)
            for (long cx = cellOf(x0); cx <= cellOf(x1); ++cx) {
                const Cell* c = find(cx, cy);
                if (c)
                    for (int index = c->head; index >= 0; index = next_[index])
                        f(index);
            }
    }

private:
    struct Cell
    {
        long cx = 0;
        long cy = 0;
        int head = -1; // -1: an empty slot
        int tail = -1;
    };

    // As std::floor, without the library call.
    long cellOf(float v) const
    {
        const float q = v / cell_;
        auto i = static_cast<long>(q);
        if (static_cast<float>(i) > q)
            --i;
        return i;
    }
    std::size_t slot(long cx, long cy) const
    {
        const auto h = static_cast<std::uint32_t>(cx) * 0x9E3779B1u ^
                       static_cast<std::uint32_t>(cy) * 0x85EBCA77u;
        return (h ^ (h >> 15)) & (cells_.size() - 1);
    }
    const Cell* find(long cx, long cy) const
    {
        for (std::size_t i = slot(cx, cy);; i = (i + 1) & (cells_.size() - 1)) {
            const Cell& c = cells_[i];
            if (c.head < 0)
                return nullptr;
            if (c.cx == cx && c.cy == cy)
                return &c;
        }
    }
    // The cell, made if new (its head set by add()).
    Cell& cell(long cx, long cy)
    {
        if ((used_ + 1) * 4 > cells_.size() * 3) // (three quarters full at most)
            grow();
        std::size_t i = slot(cx, cy);
        for (;; i = (i + 1) & (cells_.size() - 1)) {
            Cell& c = cells_[i];
            if (c.head < 0)
                break;
            if (c.cx == cx && c.cy == cy)
                return c;
        }
        ++used_;
        cells_[i].cx = cx;
        cells_[i].cy = cy;
        return cells_[i];
    }
    void grow()
    {
        std::vector<Cell> old;
        old.swap(cells_);
        cells_.assign(old.empty() ? 1024 : old.size() * 2, Cell{});
        for (const Cell& c : old)
            if (c.head >= 0) {
                std::size_t i = slot(c.cx, c.cy);
                while (cells_[i].head >= 0)
                    i = (i + 1) & (cells_.size() - 1);
                cells_[i] = c;
            }
    }

    const std::vector<Point>& points_;
    float cell_;
    std::vector<Cell> cells_;
    std::size_t used_ = 0;
    std::vector<int> next_; // [point]: the next in its cell, or -1
};

std::vector<Point> g_segPoints;   // corners along each seg, in order from v1
std::vector<int> g_segPointFirst; // [seg] .. [seg + 1] in g_segPoints

// The points strictly inside segment a..b, in order from a.
void pointsAlong(const std::vector<Point>& points, const PointGrid& grid, Point a, Point b,
                 std::vector<std::pair<float, Point>>& found)
{
    found.clear();
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 4 * kWeld)
        return;
    grid.query(std::min(a.x, b.x) - kWeld, std::min(a.y, b.y) - kWeld, std::max(a.x, b.x) + kWeld,
               std::max(a.y, b.y) + kWeld, [&](int index) {
                   const Point& p = points[index];
                   const float along = ((p.x - a.x) * dx + (p.y - a.y) * dy) / length;
                   if (along <= 2 * kWeld || along >= length - 2 * kWeld)
                       return;
                   if (std::fabs((p.x - a.x) * dy - (p.y - a.y) * dx) / length >= kWeld)
                       return;
                   found.emplace_back(along, p);
               });
    std::sort(found.begin(), found.end(),
              [](const auto& l, const auto& r) { return l.first < r.first; });
}

void shareEdges()
{
    const std::uint64_t start = platform::system().microseconds();
    const std::size_t cornersBefore = g_points.size();
    // One point for corners closer than kWeld; the map's vertexes come
    // first, so corners on them take their exact position (walls use it).
    // (Each step's grid is freed before the next: the weld grid has a cell
    // a point, megabytes for a big map, and building Legacy of Rust's MAP13
    // ran out of memory after other levels with it kept to the end.)
    std::vector<Point> points;
    {
        PointGrid weldGrid(points, 1.0f);
        auto weld = [&](Point p) {
            int found = -1;
            weldGrid.query(p.x - kWeld, p.y - kWeld, p.x + kWeld, p.y + kWeld, [&](int index) {
                if (found < 0 && std::fabs(points[index].x - p.x) < kWeld &&
                    std::fabs(points[index].y - p.y) < kWeld)
                    found = index;
            });
            if (found >= 0)
                return points[found];
            points.push_back(p);
            weldGrid.add(static_cast<int>(points.size()) - 1);
            return p;
        };
        for (int i = 0; i < P_Level().vertexes.size(); ++i)
            weld({toFloat(P_Level().vertexes[i].x), toFloat(P_Level().vertexes[i].y)});
        for (Point& p : g_points)
            p = weld(p);
    }

    {
        PointGrid grid(points, 64.0f);
        for (int i = 0; i < static_cast<int>(points.size()); ++i)
            grid.add(i);

        // Every polygon edge gets the corners that lie on it: first only
        // those added are found (and how many on each edge), then the
        // polygons are spread out in place, from the end. (A second copy of
        // all the corners was 3 MB on Legacy of Rust's MAP13, more than a
        // real PSP had left.)
        std::vector<Point> added;
        std::vector<unsigned char> addedOnEdge(g_points.size()); // [corner]: on the edge from it
        std::vector<std::pair<float, Point>> found;
        for (const Piece& piece : g_pieces) {
            const std::size_t mark = added.size();
            int count = piece.count;
            for (int k = 0; k < piece.count && count <= kMaxPolygonVertices; ++k) {
                const Point a = g_points[piece.first + k];
                const Point b = g_points[piece.first + (k + 1) % piece.count];
                pointsAlong(points, grid, a, b, found);
                Point last = a;
                int onEdge = 0;
                for (const auto& f : found)
                    if (last.x != f.second.x || last.y != f.second.y) {
                        added.push_back(f.second);
                        last = f.second;
                        ++onEdge;
                    }
                addedOnEdge[piece.first + k] = static_cast<unsigned char>(std::min(onEdge, 255));
                count += onEdge;
            }
            if (count > kMaxPolygonVertices) { // keep it as it was
                added.resize(mark);
                std::fill_n(addedOnEdge.begin() + piece.first, piece.count, 0);
            }
        }
        // (The pieces' corners lie one after another, as storePiece put
        // them: each is moved no nearer the front, read before written over.)
        std::size_t write = g_points.size() + added.size();
        std::size_t take = added.size();
        g_points.resize(write);
        for (std::size_t i = g_pieces.size(); i-- > 0;) {
            Piece& piece = g_pieces[i];
            const std::size_t end = write;
            for (int k = piece.count; k-- > 0;) {
                for (int j = addedOnEdge[piece.first + k]; j > 0; --j)
                    g_points[--write] = added[--take];
                g_points[--write] = g_points[piece.first + k];
            }
            piece.first = static_cast<int>(write);
            piece.count = static_cast<int>(end - write);
        }
        std::vector<Point>().swap(added);
        std::vector<unsigned char>().swap(addedOnEdge);

        // The corners along each seg: its walls are split there to match.
        const int segCount = P_Level().segs.size();
        g_segPoints.clear();
        g_segPointFirst.assign(static_cast<std::size_t>(segCount) + 1, 0);
        for (int i = 0; i < segCount; ++i) {
            g_segPointFirst[i] = static_cast<int>(g_segPoints.size());
            const Point a{toFloat(P_Level().segs[i].v1->x), toFloat(P_Level().segs[i].v1->y)};
            const Point b{toFloat(P_Level().segs[i].v2->x), toFloat(P_Level().segs[i].v2->y)};
            pointsAlong(points, grid, a, b, found);
            for (const auto& f : found)
                g_segPoints.push_back(f.second);
        }
        g_segPointFirst[segCount] = static_cast<int>(g_segPoints.size());
    }
    std::vector<Point>().swap(points);
    // (The corners are not shrunk to fit: the room spare at their end is a
    // few hundred KiB, and a shrunk copy, made beside them, split up the
    // free memory left for the game.)
    I_Printf("hw: shared edges: %d corners added to polygons, %d to walls, in %u ms\n",
             static_cast<int>(g_points.size() - cornersBefore),
             static_cast<int>(g_segPoints.size()),
             static_cast<unsigned>((platform::system().microseconds() - start) / 1000));
}

// The bounding boxes of the two sides of each node, as R_CheckBBox uses
// them, grown to hold the floor polygons below. The map's own boxes
// (node_t::bbox) only bound the segs. A subsector's polygon is also bounded
// by partition lines and can reach well outside the box of its segs, so
// culling with the map's boxes dropped floors that were in view: the sky
// showed through the floor near the player at some angles.
using NodeBox = std::array<fixed_t, 4>;
std::vector<NodeBox> g_nodeBoxes; // [node * 2 + side]

void growBox(NodeBox& box, const fixed_t* other)
{
    box[BOXTOP] = std::max(box[BOXTOP], other[BOXTOP]);
    box[BOXBOTTOM] = std::min(box[BOXBOTTOM], other[BOXBOTTOM]);
    box[BOXLEFT] = std::min(box[BOXLEFT], other[BOXLEFT]);
    box[BOXRIGHT] = std::max(box[BOXRIGHT], other[BOXRIGHT]);
}

// The box of everything below a node's child; fills g_nodeBoxes on the way.
NodeBox geometryBox(int child)
{
    NodeBox box;
    box[BOXTOP] = box[BOXRIGHT] = INT_MIN;
    box[BOXBOTTOM] = box[BOXLEFT] = INT_MAX;
    if (child & NF_SUBSECTOR) {
        const SubsectorGeometry& geometry =
            g_subsectorGeometry[child == -1 ? 0 : child & ~NF_SUBSECTOR];
        // A unit of margin covers the rounding to fixed point.
        auto toFixed = [](float v) {
            return static_cast<fixed_t>(std::clamp(v, -32767.0f, 32767.0f) * FRACUNIT);
        };
        for (int i = 0; i < geometry.pieceCount; ++i) {
            const Piece& piece = g_pieces[geometry.firstPiece + i];
            for (int k = 0; k < piece.count; ++k) {
                const Point& p = g_points[piece.first + k];
                NodeBox point;
                point[BOXTOP] = toFixed(p.y + 1);
                point[BOXBOTTOM] = toFixed(p.y - 1);
                point[BOXLEFT] = toFixed(p.x - 1);
                point[BOXRIGHT] = toFixed(p.x + 1);
                growBox(box, point.data());
            }
        }
        return box;
    }
    for (int side = 0; side < 2; ++side) {
        NodeBox below = geometryBox(P_Level().nodes[child].children[side]);
        growBox(below, P_Level().nodes[child].bbox[side]);
        g_nodeBoxes[static_cast<std::size_t>(child) * 2 + side] = below;
        growBox(box, below.data());
    }
    return box;
}

// SubsectorGeometry's box: everything drawSubsector draws but the things.
void subsectorBounds()
{
    for (int i = 0; i < P_Level().subsectors.size(); ++i) {
        SubsectorGeometry& geometry = g_subsectorGeometry[i];
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        auto add = [&](float x, float y) {
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            y0 = std::min(y0, y);
            y1 = std::max(y1, y);
        };
        for (int k = 0; k < geometry.pieceCount; ++k) {
            const Piece& piece = g_pieces[geometry.firstPiece + k];
            for (int j = 0; j < piece.count; ++j)
                add(g_points[piece.first + j].x, g_points[piece.first + j].y);
        }
        const subsector_t& sub = P_Level().subsectors[i];
        for (int k = 0; k < sub.numlines; ++k) {
            const seg_t& seg = P_Level().segs[sub.firstline + k];
            add(toFloat(seg.v1->x), toFloat(seg.v1->y));
            add(toFloat(seg.v2->x), toFloat(seg.v2->y));
        }
        geometry.minX = x0 - 1;
        geometry.minY = y0 - 1;
        geometry.maxX = x1 + 1;
        geometry.maxY = y1 + 1;
    }
}

// ---------------------------------------------------------------------------
// Geometry cache
// ---------------------------------------------------------------------------
//
// The biggest maps take seconds to build on the PSP (Legacy of Rust's
// MAP13: eight). Their geometry is kept in the game's cache on the Memory
// Stick (game/d_cache: CACHE/<game>/<key>.GEO), keyed by the level data it
// is built from and kGeometryVersion, and read back the next time.
// (tools/regress.sh hardware compares a level's geometry built and read
// back from the cache.)

constexpr std::uint32_t kCacheMagic = 0x4d4f4547; // "GEOM"
constexpr std::uint32_t kCacheVersion = 2;
// The kept geometry's version: RAISE IT (any other value) whenever what is
// kept changes, its layout or how it is built, here or elsewhere; an
// older build's files are then deleted (d_cache), not read. tools/cachetest.sh
// (verify) fails until it is raised and the new geometry blessed
// (tests/cache/golden.txt). (Once this file's source digest.)
constexpr std::uint64_t kGeometryVersion = 0x884ac22c0d6823caULL;

static_assert(std::is_trivially_copyable_v<Point> && std::is_trivially_copyable_v<Piece> &&
              std::is_trivially_copyable_v<SubsectorGeometry> &&
              std::is_trivially_copyable_v<NodeBox>);

struct CacheHeader
{
    std::uint32_t magic = kCacheMagic;
    std::uint32_t version = kCacheVersion;
    std::uint64_t key = 0;
    std::uint32_t points = 0, pieces = 0, subsectors = 0, segPoints = 0, segPointFirst = 0,
                  nodeBoxes = 0;
};

class Fnv
{
public:
    void add(const void* data, std::size_t bytes)
    {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < bytes; ++i)
            hash_ = (hash_ ^ p[i]) * 0x100000001b3ull;
    }
    void add(std::int64_t value) { add(&value, sizeof value); }
    std::uint64_t value() const { return hash_; }

private:
    std::uint64_t hash_ = 0xcbf29ce484222325ull;
};

// What the geometry is built from: the level's vertexes, segs, subsectors
// and nodes, the grid, and this build of the game (a new build may build
// it differently).
std::uint64_t geometryKey()
{
    Fnv h;
    h.add(kCacheVersion);
    h.add(kGeometryVersion);
    h.add(static_cast<std::int64_t>(g_grid));
    const auto& level = P_Level();
    h.add(level.vertexes.size());
    for (const vertex_t& v : level.vertexes) {
        h.add(v.x);
        h.add(v.y);
    }
    h.add(level.segs.size());
    for (const seg_t& seg : level.segs) {
        h.add(seg.v1->x);
        h.add(seg.v1->y);
        h.add(seg.v2->x);
        h.add(seg.v2->y);
    }
    h.add(level.subsectors.size());
    for (const subsector_t& sub : level.subsectors) {
        h.add(sub.firstline);
        h.add(sub.numlines);
    }
    h.add(level.nodes.size());
    for (const node_t& node : level.nodes)
        h.add(&node, sizeof node);
    return h.value();
}

template <typename T>
bool readArray(CacheReader& in, std::vector<T>& out, std::uint32_t count)
{
    out.resize(count);
    return in.read(out.data(), out.size() * sizeof(T));
}

template <typename T>
void writeArray(CacheWriter& out, const std::vector<T>& v)
{
    out.write(v.data(), v.size() * sizeof(T));
}

// The level's geometry from the game's cache (d_cache: read straight into
// the arrays); false (nothing changed) when it is not there, or not this
// level's, or damaged.
// What a level's kept geometry is (its label: DC_Label), and the version of
// the code that makes it: this file's source (an older build's is deleted).
std::string geometryLabel()
{
    return DC_Label("GEO", G_MapName(G_Session().gameepisode, G_Session().gamemap));
}
[[maybe_unused]] const bool g_geometryKind = DC_RegisterKind("GEO", kGeometryVersion);

bool readCachedGeometry(std::uint64_t key)
{
    CacheReader in;
    if (!in.open(key, "GEO", geometryLabel()))
        return false;
    CacheHeader header;
    const auto& level = P_Level();
    if (!in.read(&header, sizeof header) || header.magic != kCacheMagic ||
        header.version != kCacheVersion || header.key != key ||
        header.subsectors != static_cast<std::uint32_t>(level.subsectors.size()) ||
        header.segPointFirst != static_cast<std::uint32_t>(level.segs.size()) + 1 ||
        header.nodeBoxes != static_cast<std::uint32_t>(level.nodes.size()) * 2) {
        in.close(false);
        return false;
    }
    const std::size_t expected =
        header.points * sizeof(Point) + header.pieces * sizeof(Piece) +
        header.subsectors * sizeof(SubsectorGeometry) + header.segPoints * sizeof(Point) +
        header.segPointFirst * sizeof(int) + header.nodeBoxes * sizeof(NodeBox);
    bool ok = in.left() == expected && readArray(in, g_points, header.points) &&
              readArray(in, g_pieces, header.pieces) &&
              readArray(in, g_subsectorGeometry, header.subsectors) &&
              readArray(in, g_segPoints, header.segPoints) &&
              readArray(in, g_segPointFirst, header.segPointFirst) &&
              readArray(in, g_nodeBoxes, header.nodeBoxes);
    // Everything the renderer indexes with, in range.
    for (std::size_t i = 0; ok && i < g_pieces.size(); ++i)
        ok = g_pieces[i].first >= 0 && g_pieces[i].count >= 0 &&
             g_pieces[i].first + std::int64_t{g_pieces[i].count} <=
                 static_cast<std::int64_t>(g_points.size());
    for (std::size_t i = 0; ok && i < g_subsectorGeometry.size(); ++i)
        ok = g_subsectorGeometry[i].firstPiece >= 0 && g_subsectorGeometry[i].pieceCount >= 0 &&
             g_subsectorGeometry[i].firstPiece + std::int64_t{g_subsectorGeometry[i].pieceCount} <=
                 static_cast<std::int64_t>(g_pieces.size());
    for (std::size_t i = 0; ok && i < g_segPointFirst.size(); ++i)
        ok = g_segPointFirst[i] >= (i ? g_segPointFirst[i - 1] : 0) &&
             g_segPointFirst[i] <= static_cast<int>(g_segPoints.size());
    in.close(ok);
    if (!ok) {
        g_points.clear();
        g_pieces.clear();
        g_subsectorGeometry.assign(level.subsectors.size(), {});
        g_segPoints.clear();
        g_segPointFirst.clear();
        g_nodeBoxes.clear();
        I_Printf("hw: the cached geometry is damaged: built again\n");
    }
    return ok;
}

// (In the background: the arrays stay as they are until the next level's
// releaseGeometry, which waits for the write first.)
bool writeCachedGeometry(std::uint64_t key)
{
    CacheWriter out;
    if (!out.open(key, "GEO", geometryLabel(), true))
        return false;
    CacheHeader header;
    header.key = key;
    header.points = static_cast<std::uint32_t>(g_points.size());
    header.pieces = static_cast<std::uint32_t>(g_pieces.size());
    header.subsectors = static_cast<std::uint32_t>(g_subsectorGeometry.size());
    header.segPoints = static_cast<std::uint32_t>(g_segPoints.size());
    header.segPointFirst = static_cast<std::uint32_t>(g_segPointFirst.size());
    header.nodeBoxes = static_cast<std::uint32_t>(g_nodeBoxes.size());
    out.write(&header, sizeof header);
    writeArray(out, g_points);
    writeArray(out, g_pieces);
    writeArray(out, g_subsectorGeometry);
    writeArray(out, g_segPoints);
    writeArray(out, g_segPointFirst);
    writeArray(out, g_nodeBoxes);
    return out.close();
}

// A digest of the geometry (-geomhash: the cached and the built compared).
std::uint32_t geometryDigest()
{
    Fnv h;
    h.add(g_points.data(), g_points.size() * sizeof(Point));
    h.add(g_pieces.data(), g_pieces.size() * sizeof(Piece));
    h.add(g_subsectorGeometry.data(), g_subsectorGeometry.size() * sizeof(SubsectorGeometry));
    h.add(g_segPoints.data(), g_segPoints.size() * sizeof(Point));
    h.add(g_segPointFirst.data(), g_segPointFirst.size() * sizeof(int));
    h.add(g_nodeBoxes.data(), g_nodeBoxes.size() * sizeof(NodeBox));
    return static_cast<std::uint32_t>(h.value() ^ (h.value() >> 32));
}

void buildGeometryUnchecked();

// Where the level's preparation went (the log's breakdown), in ms.
struct PrepareTimes
{
    int polygons = 0;
    int edges = 0;
    int boxes = 0;
};
PrepareTimes g_prepareTimes;

// Frees the level geometry's memory (not only empties it).
void releaseGeometry()
{
    DC_FinishWrites(); // (the last level's still being written from them)
    std::vector<Point>().swap(g_points);
    std::vector<Piece>().swap(g_pieces);
    std::vector<SubsectorGeometry>().swap(g_subsectorGeometry);
    std::vector<Point>().swap(g_segPoints);
    std::vector<int>().swap(g_segPointFirst);
    std::vector<NodeBox>().swap(g_nodeBoxes);
}

// Builds the level geometry, or gives up on it, freeing what it took, when
// it does not fit in memory. The last level's is freed first: its arrays,
// kept and grown level after level, left a big map's no room in one piece
// (PREPARE CACHE: Legacy of Rust's MAP13 after twelve others).
void buildGeometry()
{
    g_geometryValid = false;
    releaseGeometry();
    const std::size_t largest = platform::system().largestHeapBlock();
    try {
        buildGeometryUnchecked();
        if (const std::size_t after = platform::system().largestHeapBlock())
            I_Printf("hw: the largest free block %zu KiB before the geometry, %zu KiB after\n",
                     largest / 1024, after / 1024);
    } catch (const std::bad_alloc&) {
        g_geometryValid = false;
        g_geometryTooBig = true;
        releaseGeometry();
        I_Printf("hw: not enough memory for this level's geometry (the largest free block %zu "
                 "KiB): drawn in software\n",
                 largest / 1024);
    }
}

// Builds the level geometry from the map (see buildNode, shareEdges).
void buildLevelGeometry()
{
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (int i = 0; i < P_Level().vertexes.size(); ++i) {
        x0 = std::min<double>(x0, toFloat(P_Level().vertexes[i].x));
        x1 = std::max<double>(x1, toFloat(P_Level().vertexes[i].x));
        y0 = std::min<double>(y0, toFloat(P_Level().vertexes[i].y));
        y1 = std::max<double>(y1, toFloat(P_Level().vertexes[i].y));
    }
    const DPolygon box{corner(x0 - 64, y0 - 64), corner(x1 + 64, y0 - 64), corner(x1 + 64, y1 + 64),
                       corner(x0 - 64, y1 + 64)};
    auto& clock = platform::system();
    std::uint64_t mark = clock.microseconds();
    auto lap = [&clock, &mark]() {
        const std::uint64_t now = clock.microseconds();
        const int ms = static_cast<int>((now - mark) / 1000);
        mark = now;
        return ms;
    };
    if (P_Level().nodes.size() == 0)
        buildSubsector(0, box);
    else
        buildNode(P_Level().nodes.size() - 1, box);
    g_prepareTimes.polygons = lap();
    shareEdges();
    g_prepareTimes.edges = lap();
    subsectorBounds();
    g_nodeBoxes.assign(static_cast<std::size_t>(P_Level().nodes.size()) * 2, {});
    if (P_Level().nodes.size() > 0)
        geometryBox(P_Level().nodes.size() - 1);
    g_prepareTimes.boxes = lap();
}

void buildGeometryUnchecked()
{
    g_grid = hwTest() == HwTest::FineFloors ? kFineGrid : kLightGrid;
    g_points.clear();
    g_pieces.clear();
    g_subsectorGeometry.assign(P_Level().subsectors.size(), {});
    auto& clock = platform::system();
    const std::uint64_t key = geometryKey();
    // -nogeocache: always built.
    static const bool useCache = M_CheckParm("-nogeocache") == 0;
    const std::uint64_t readStart = clock.microseconds();
    if (useCache && readCachedGeometry(key)) {
        g_prepareTimes = {static_cast<int>((clock.microseconds() - readStart) / 1000), 0, 0};
        I_Printf("hw: level geometry read from the cache in %d ms\n", g_prepareTimes.polygons);
    } else {
        buildLevelGeometry();
        if (useCache) {
            const std::uint64_t writeStart = clock.microseconds();
            if (writeCachedGeometry(key))
                I_Printf("hw: level geometry kept for next time (written in the background), "
                         "%d ms here\n",
                         static_cast<int>((clock.microseconds() - writeStart) / 1000));
        }
    }
    g_geometryValid = true;
    if (M_CheckParm("-geomhash"))
        I_Printf("hw: geometry digest %08x\n", static_cast<unsigned>(geometryDigest()));


    // Summary in the log: areas left without a floor polygon show the sky
    // through the floor.
    int empty = 0;
    for (int i = 0; i < P_Level().subsectors.size(); ++i) {
        if (g_subsectorGeometry[i].pieceCount > 0)
            continue;
        if (++empty <= 5) {
            const seg_t& seg = P_Level().segs[P_Level().subsectors[i].firstline];
            I_Printf("hw: subsector %d (sector %d, %d segs, near %d,%d) has no floor polygon\n", i,
                     static_cast<int>(P_Level().subsectors[i].sector - P_Level().sectors),
                     P_Level().subsectors[i].numlines, seg.v1->x >> FRACBITS,
                     seg.v1->y >> FRACBITS);
        }
    }
    I_Printf("hw: level geometry: %d subsectors, %d polygons, %d without a floor\n",
             P_Level().subsectors.size(), static_cast<int>(g_pieces.size()), empty);
}

// ---------------------------------------------------------------------------
// Scene
// ---------------------------------------------------------------------------

struct Frame
{
    platform::Renderer3D* renderer = nullptr;
    float ex = 0, ey = 0, ez = 0; // eye
    float fx = 0, fy = 0;         // forward
    float rx = 0, ry = 0;         // right
    int extralight = 0;
    const byte* fixedRemap = nullptr;     // fixed colormap (light amp, invulnerability)
    const byte* remap = nullptr;          // the subsector being drawn's (see colormapRemap)
    std::uint32_t fade = 0;               // its colormap's fade colour (see fadeColor), 0: black
    const sector_t* realSector = nullptr; // the subsector's own sector (not as seen)
};

Frame g_frame;

// ---------------------------------------------------------------------------
// Skies
// ---------------------------------------------------------------------------
//
// The main sky is drawn first, behind everything; sky surfaces only write
// depth, so it shows through them. Other skies in the same view (Boom's
// transfers in some sectors, ID24's flats as skies) are drawn after the
// scene where their surfaces still show: those surfaces mark the stencil
// (Renderer3D::setSkyMark).

// Boom's sky transfer the main sky is (the map's first), or -1.
int g_skyLine = -1;

// The main sky's texture when it is a flat's (ID24's flatmapping, on levels
// showing no other), or -1: the level's.
int g_skyTexture = -1;

// A sky surface's sky, as the software renderer picks it (R_Subsector): a
// Boom transfer (line + 1), an ID24 flat's sky (-(texture + 1)), or the
// level's own (0).
int skyKeyOf(const sector_t* real, const sector_t* seen, bool ceiling)
{
    if (P_Level().boom && real->skyline >= 0)
        return real->skyline + 1;
    const int texture = ceiling ? seen->ceilingsky : seen->floorsky;
    return texture >= 0 ? -(texture + 1) : 0;
}

int mainSkyKey()
{
    if (g_skyLine >= 0 && P_Level().boom)
        return g_skyLine + 1;
    return g_skyTexture >= 0 ? -(g_skyTexture + 1) : 0;
}

// This frame's other skies: their keys, by mark (1 to 15).
std::array<int, 16> g_otherSkies;
int g_otherSkyCount = 0;

// The stencil mark of a sky surface showing `key`: 0 for the main sky (or
// past 15 others, which show as the main one).
int skyMark(int key)
{
    if (key == mainSkyKey())
        return 0;
    for (int i = 1; i <= g_otherSkyCount; ++i)
        if (g_otherSkies[i] == key)
            return i;
    if (g_otherSkyCount == 15)
        return 0;
    g_otherSkies[++g_otherSkyCount] = key;
    return g_otherSkyCount;
}

// The palette remap drawing with a colormap other than the usual one (an
// ID24 tint, Boom's 242 for the view): its brightest row. (The hardware
// darkens by the vertex colours, so a tint's darker rows are only
// approximated: dark colours stay dark, without the tint's own shading.)
// The fixed colormap (light amp, invulnerability) comes first.
const byte* colormapRemap(const lighttable_t* colormap)
{
    if (g_frame.fixedRemap)
        return g_frame.fixedRemap;
    return colormap == R_Data().colormaps ? nullptr : colormap;
}

// The colour a colormap fades to as it darkens (0xBBGGRR; 0 when it fades
// to black, as Doom's own does). Fog and water colormaps fade to a colour:
// the hardware darkens by the vertex colours, so a second pass adds this
// colour in proportion to the darkness (Blend3D::Fog), which a colormap
// made by fading each colour towards it matches.
std::uint32_t fadeColor(const lighttable_t* colormap)
{
    if (!colormap || colormap == R_Data().colormaps)
        return 0;
    static std::unordered_map<const lighttable_t*, std::uint32_t> fades;
    const auto found = fades.find(colormap);
    if (found != fades.end())
        return found->second;
    const auto* pal = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    // The darkest row's average colour.
    int sum[3] = {};
    for (int i = 0; i < 256; ++i)
        for (int c = 0; c < 3; ++c)
            sum[c] += pal[colormap[(NUMCOLORMAPS - 1) * 256 + i] * 3 + c];
    const std::uint32_t r = sum[0] / 256;
    const std::uint32_t g = sum[1] / 256;
    const std::uint32_t b = sum[2] / 256;
    // Nearly black: the vertex colours alone are right.
    const std::uint32_t fade = r + g + b < 24 ? 0 : (b << 16 | g << 8 | r);
    fades.emplace(colormap, fade);
    return fade;
}

// The fog pass's colour at a vertex lit `color` (grey): the fade colour,
// as much as the vertex is dark.
std::uint32_t fogColor(std::uint32_t fade, std::uint32_t color)
{
    const std::uint32_t dark = 255 - (color & 0xff);
    const std::uint32_t r = (fade & 0xff) * dark / 255;
    const std::uint32_t g = (fade >> 8 & 0xff) * dark / 255;
    const std::uint32_t b = (fade >> 16 & 0xff) * dark / 255;
    return 0xff000000u | b << 16 | g << 8 | r;
}

// Draws the fog pass over a polygon just drawn, opaque or masked (see
// fadeColor).
void drawFog(std::uint32_t fade, const Texture3D& texture, const Vertex3D* vertices, int count)
{
    Vertex3D fogged[kMaxPolygonVertices];
    for (int i = 0; i < count; ++i) {
        fogged[i] = vertices[i];
        fogged[i].color = fogColor(fade, vertices[i].color);
    }
    g_frame.renderer->drawPolygon(texture, Blend3D::Fog, fogged, count);
}

// Remaps combining a player translation with a colormap's, for this
// frame (kept until the scene is drawn: deferred sprites use them).
struct CombinedRemap
{
    const byte* colormap;
    const byte* translation;
    byte table[256];
};
std::deque<CombinedRemap> g_combinedRemaps;

struct DeferredSprite
{
    Texture3D texture;
    const byte* remap;
    Vertex3D vertices[4];
    float depth = 0; // drawn far to near
};
std::vector<DeferredSprite> g_translucent;

float depthOf(float x, float y)
{
    return (x - g_frame.ex) * g_frame.fx + (y - g_frame.ey) * g_frame.fy;
}

// Half the view's width as an angle: 45 degrees on the classic screen,
// more in widescreen (the same scale, a wider view).
angle_t viewHalfAngle()
{
    const int width = R_View().scaledviewwidth;
    const int classic = R_View().nonwidewidth;
    if (width == classic || classic <= 0)
        return ANG45;
    constexpr float kTurn = 4294967296.0f / 6.28318530718f; // angle units per radian
    return static_cast<angle_t>(std::atan(static_cast<float>(width) / static_cast<float>(classic)) *
                                kTurn);
}

// The hardware view, as columns for occlusion: its half angle each side,
// and a degree more so walls just past the edge still count. Doom's own
// column table (viewangletox) ends at its clip angle, inside the hardware
// view: the strip beyond it fell into the edge columns, which could never
// be marked solid, and the walk went on through everything behind walls
// there.
constexpr int kColumns = 320;
angle_t g_wide = ANG45 + ANG45 / 45; // set for each frame (drawScene)

// The column of each direction (as viewangletox, over the wider view).
const std::array<std::int16_t, FINEANGLES / 2>& angleColumns()
{
    static std::array<std::int16_t, FINEANGLES / 2> columns;
    static angle_t builtFor = 0;
    if (builtFor != g_wide) {
        builtFor = g_wide;
        constexpr float kRadians = 6.28318530718f / 4294967296.0f;
        const float wide = static_cast<float>(g_wide) * kRadians;
        const float edge = std::tan(wide);
        for (int i = 0; i < FINEANGLES / 2; ++i) {
            const auto angle =
                static_cast<int>((static_cast<angle_t>(i) << ANGLETOFINESHIFT) - ANG90);
            const float r = std::clamp(static_cast<float>(angle) * kRadians, -wide, wide);
            const float x = kColumns * 0.5f * (1.0f - std::tan(r) / edge);
            columns[i] = static_cast<std::int16_t>(
                std::clamp(static_cast<int>(std::lround(x)), 0, kColumns));
        }
    }
    return columns;
}

// The view columns [x1, x2) between the directions to two map points (a
// left of b when facing them): R_AddLine's angle clipping, with Doom's
// angles and a column table (integer lookups, unlike atan2/tan). False when
// the span lies outside the view or faces away (180 degrees or more).
// (From the angles to the two points: R_PointToAngle.)
bool columnSpanOf(angle_t to1, angle_t to2, int& x1, int& x2)
{
    angle_t angle1 = to1 - R_View().view.angle;
    angle_t angle2 = to2 - R_View().view.angle;
    const angle_t span = angle1 - angle2;
    if (span >= ANG180)
        return false;
    angle_t tspan = angle1 + g_wide;
    if (tspan > 2 * g_wide) {
        tspan -= 2 * g_wide;
        if (tspan >= span)
            return false; // off the left edge
        angle1 = g_wide;
    }
    tspan = g_wide - angle2;
    if (tspan > 2 * g_wide) {
        tspan -= 2 * g_wide;
        if (tspan >= span)
            return false; // off the right edge
        angle2 = -g_wide;
    }
    const auto& columns = angleColumns();
    x1 = columns[(angle1 + ANG90) >> ANGLETOFINESHIFT];
    x2 = columns[(angle2 + ANG90) >> ANGLETOFINESHIFT];
    return true;
}

// The angle from the eye to each map vertex (R_PointToAngle, an integer
// division and a table), worked out once a frame: the segs meeting at a
// vertex share it.
std::vector<angle_t> g_vertexAngle;
std::vector<unsigned> g_vertexAngleFrame;
unsigned g_angleFrame = 0;

angle_t vertexAngle(const vertex_t* v)
{
    const auto i = static_cast<std::size_t>(v - &P_Level().vertexes[0]);
    if (i >= g_vertexAngle.size())
        return R_PointToAngle(v->x, v->y);
    if (g_vertexAngleFrame[i] != g_angleFrame) {
        g_vertexAngle[i] = R_PointToAngle(v->x, v->y);
        g_vertexAngleFrame[i] = g_angleFrame;
    }
    return g_vertexAngle[i];
}

// Doom's diminishing light: colormap = startmap - 1280 / distance, where
// startmap grows as the sector gets darker (R_InitLightTables). The colormap
// is turned into a brightness the hardware multiplies the texel by.
// `falloff`: 1280 / depth (lightFalloff), worked out once for a point lit
// more than once (a subsector's floor and ceiling share their corners).
float lightFalloff(float depth)
{
    return 1280.0f / std::max(depth, 1.0f);
}

std::uint32_t lightColorOf(int lightnum, float falloff)
{
    if (g_frame.fixedRemap)
        return 0xffffffffu;
    lightnum = std::clamp(lightnum, 0, LIGHTLEVELS - 1);
    const int startmap = (LIGHTLEVELS - 1 - lightnum) * 2 * NUMCOLORMAPS / LIGHTLEVELS;
    float level = static_cast<float>(startmap) - falloff;
    level = std::clamp(level, 0.0f, static_cast<float>(NUMCOLORMAPS - 1));
    const auto b = static_cast<std::uint32_t>(255.0f * (NUMCOLORMAPS - level) / NUMCOLORMAPS);
    return 0xff000000u | b << 16 | b << 8 | b;
}

std::uint32_t lightColor(int lightnum, float depth)
{
    return lightColorOf(lightnum, lightFalloff(depth));
}

// ---------------------------------------------------------------------------
// Occlusion
// ---------------------------------------------------------------------------
//
// The view is walked front to back, so once a solid wall (one-sided, or a
// closed door) covers part of the view, nothing further away can show there:
// Doom's visibility rule (R_AddLine, R_CheckBBox) on a row of columns across
// the hardware view (kColumns, see angleColumns). A span is
// tested a column wider on each side than it rounded to, so rounding can only
// let extra geometry through, never hide visible geometry. Solid spans are
// marked exactly: marked a column narrower instead, two walls meeting at a
// corner left a two-column crack that hid nothing behind it, and every room
// has such corners.

std::vector<char> g_solidColumns;

bool columnsHidden(int x1, int x2)
{
    // A span narrower than a column still counts; one at the very edge
    // (x1 == kColumns) is the edge column, not nothing (which counted as
    // hidden and left a strip at the right edge of the view).
    x1 = std::clamp(x1 - 1, 0, kColumns - 1);
    x2 = std::clamp(x2 + 1, x1 + 1, kColumns);
    for (int x = x1; x < x2; ++x)
        if (!g_solidColumns[x])
            return false;
    return true;
}

void markColumnsSolid(int x1, int x2)
{
    for (int x = std::max(x1, 0); x < std::min(x2, kColumns); ++x)
        g_solidColumns[x] = 1;
}

// R_CheckBBox: false when the box is hidden or outside the view.
bool boxUnoccluded(const fixed_t* box)
{
    int boxx;
    if (R_View().view.x <= box[BOXLEFT])
        boxx = 0;
    else if (R_View().view.x < box[BOXRIGHT])
        boxx = 1;
    else
        boxx = 2;
    int boxy;
    if (R_View().view.y >= box[BOXTOP])
        boxy = 0;
    else if (R_View().view.y > box[BOXBOTTOM])
        boxy = 1;
    else
        boxy = 2;
    const int boxpos = (boxy << 2) + boxx;
    if (boxpos == 5)
        return true; // the eye is inside

    // The two corners that bound the box as seen from the eye.
    static const int corners[12][4] = {{3, 0, 2, 1}, {3, 0, 2, 0}, {3, 1, 2, 0}, {0},
                                       {2, 0, 2, 1}, {0, 0, 0, 0}, {3, 1, 3, 0}, {0},
                                       {2, 0, 3, 1}, {2, 1, 3, 1}, {2, 1, 3, 0}};
    const int* c = corners[boxpos];
    // Sitting on a line: the box surrounds the eye's side, always visible
    // (R_CheckBBox). Without this, boxes right beside the player were culled
    // and floor near the player vanished at some positions and angles.
    const angle_t to1 = R_PointToAngle(box[c[0]], box[c[1]]);
    const angle_t to2 = R_PointToAngle(box[c[2]], box[c[3]]);
    if (to1 - to2 >= ANG180)
        return true;
    int x1;
    int x2;
    if (!columnSpanOf(to1, to2, x1, x2)) // (the same two angles)
        return false;
    return !columnsHidden(x1, x2);
}

bool boxVisible(const fixed_t* box)
{
    const float x0 = toFloat(box[BOXLEFT]);
    const float x1 = toFloat(box[BOXRIGHT]);
    const float y0 = toFloat(box[BOXBOTTOM]);
    const float y1 = toFloat(box[BOXTOP]);
    if (g_frame.ex >= x0 && g_frame.ex <= x1 && g_frame.ey >= y0 && g_frame.ey <= y1)
        return true;
    const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    bool anyRight = false, anyLeft = false, anyAhead = false;
    for (const Point& c : corners) {
        const float dx = c.x - g_frame.ex;
        const float dy = c.y - g_frame.ey;
        const float depth = dx * g_frame.fx + dy * g_frame.fy;
        const float lateral = dx * g_frame.rx + dy * g_frame.ry;
        const float reach = depth * 1.1f; // 45 degrees each side, with a margin
        anyRight |= reach - lateral >= 0; // inside the right edge
        anyLeft |= reach + lateral >= 0;  // inside the left edge
        anyAhead |= depth >= -1.0f;
    }
    return anyRight && anyLeft && anyAhead;
}

Vertex3D vertex(float u, float v, std::uint32_t color, float x, float y, float z)
{
    return {u, v, color, x, y, z};
}

// A seg's points from v1 to v2: its ends and the floor corners along it,
// with each point's distance from v1 (the texture column it shows), and
// each point's light: worked out at the first wall section drawn, once for
// the seg's upper, lower and middle sections (each section lit every inner
// point twice, as the end of one piece and the start of the next).
struct WallPoints
{
    const Point* points;
    const float* along;
    int count;
    int lightnum;
    std::uint32_t* colors;
    mutable bool lit = false;

    void light() const
    {
        if (lit)
            return;
        for (int i = 0; i < count; ++i)
            colors[i] = lightColor(lightnum, depthOf(points[i].x, points[i].y));
        lit = true;
    }
};

// A wall section from zlow to zhigh along the seg's points. `u0` is the
// texture column at the first, `rowAtTop` the texture row at zhigh. Split
// at the points (shared with the floors, and close enough for lighting)
// and, for textures whose height is not a power of two, at each vertical
// repeat (the hardware can only repeat power-of-two images).
void drawWall(int tex, Blend3D blend, const WallPoints& wall, float u0, float zlow, float zhigh,
              float rowAtTop)
{
    // Translucent (Boom's 260): two thirds the texture, drawn after the
    // solid geometry.
    const std::uint32_t alpha = blend == Blend3D::Translucent ? 0xa8000000u : 0xff000000u;
    if (zhigh <= zlow || tex <= 0)
        return;
    const CachedImage* image = wallImage(tex);
    const auto tw = static_cast<float>(image->texture.width);
    const auto th = static_cast<float>(image->texture.height);
    const auto h = static_cast<float>(image->height);
    const bool repeatsNatively = image->height == image->texture.height;
    wall.light();

    for (int i = 0; i + 1 < wall.count; ++i) {
        const Point p0 = wall.points[i];
        const Point p1 = wall.points[i + 1];
        const float ua = (u0 + wall.along[i]) / tw;
        const float ub = (u0 + wall.along[i + 1]) / tw;
        const std::uint32_t ca = (wall.colors[i] & 0xffffffu) | alpha;
        const std::uint32_t cb = (wall.colors[i + 1] & 0xffffffu) | alpha;

        auto emit = [&](float ztop, float zbottom, float vtop, float vbottom) {
            const Vertex3D quad[4] = {
                vertex(ua, vtop, ca, p0.x, p0.y, ztop),
                vertex(ub, vtop, cb, p1.x, p1.y, ztop),
                vertex(ub, vbottom, cb, p1.x, p1.y, zbottom),
                vertex(ua, vbottom, ca, p0.x, p0.y, zbottom),
            };
            if (blend == Blend3D::Translucent) {
                DeferredSprite deferred{image->texture, g_frame.remap, {}, 0};
                std::copy(std::begin(quad), std::end(quad), deferred.vertices);
                deferred.depth = depthOf((p0.x + p1.x) / 2, (p0.y + p1.y) / 2);
                g_translucent.push_back(deferred);
                return;
            }
            g_frame.renderer->drawPolygon(image->texture, blend, quad, 4);
            if (g_frame.fade)
                drawFog(g_frame.fade, image->texture, quad, 4);
        };

        if (repeatsNatively) {
            emit(zhigh, zlow, rowAtTop / th, (rowAtTop + zhigh - zlow) / th);
            continue;
        }
        float row = rowAtTop;
        float z = zhigh;
        for (int guard = 0; z > zlow && guard < 64; ++guard) {
            const float local = row - std::floor(row / h) * h;
            const float dz = std::min(h - local, z - zlow);
            emit(z, z - dz, local / th, (local + dz) / th);
            row += dz;
            z -= dz;
        }
    }
}

// A depth-only wall marked as another sky's (see skyMark).
void drawSkyWall(const WallPoints& wall, float zlow, float zhigh, int mark)
{
    g_frame.renderer->setSkyMark(mark);
    for (int i = 0; i + 1 < wall.count; ++i) {
        const Point p0 = wall.points[i];
        const Point p1 = wall.points[i + 1];
        const Vertex3D quad[4] = {
            vertex(0, 0, 0xffffffffu, p0.x, p0.y, zhigh),
            vertex(0, 0, 0xffffffffu, p1.x, p1.y, zhigh),
            vertex(0, 0, 0xffffffffu, p1.x, p1.y, zlow),
            vertex(0, 0, 0xffffffffu, p0.x, p0.y, zlow),
        };
        g_frame.renderer->drawPolygon({}, Blend3D::DepthOnly, quad, 4);
    }
    g_frame.renderer->setSkyMark(0);
}

void drawSeg(const seg_t& seg)
{
    const Point a{toFloat(seg.v1->x), toFloat(seg.v1->y)};
    const Point b{toFloat(seg.v2->x), toFloat(seg.v2->y)};
    // Only the front (right) side of a seg is drawn.
    const float side = (g_frame.ey - a.y) * (b.x - a.x) - (g_frame.ex - a.x) * (b.y - a.y);
    if (side >= 0)
        return;

    static std::vector<Point> points;
    points.clear();
    points.push_back(a);
    const auto index = static_cast<std::size_t>(&seg - P_Level().segs);
    points.insert(points.end(), g_segPoints.begin() + g_segPointFirst[index],
                  g_segPoints.begin() + g_segPointFirst[index + 1]);
    points.push_back(b);
    // Once per seg rather than per wall section (upper, lower and middle).
    static std::vector<float> along;
    along.resize(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        const float dx = points[i].x - a.x;
        const float dy = points[i].y - a.y;
        along[i] = std::sqrt(dx * dx + dy * dy);
    }

    const line_t* line = seg.linedef;
    const side_t* sidedef = seg.sidedef;
    const sector_t* front = seg.frontsector;
    const sector_t* back = seg.backsector;
    if (P_Level().boom) {
        // As the view sees them (deep water: R_FakeFlat).
        static sector_t frontTemp;
        static sector_t backTemp;
        front = R_FakeFlat(seg.frontsector, &frontTemp, nullptr, nullptr, false);
        if (back)
            back = R_FakeFlat(seg.backsector, &backTemp, nullptr, nullptr, true);
    }

    int lightnum = (front->lightlevel >> LIGHTSEGSHIFT) + g_frame.extralight;
    if (seg.v1->y == seg.v2->y)
        lightnum--;
    else if (seg.v1->x == seg.v2->x)
        lightnum++;
    static std::vector<std::uint32_t> colors;
    colors.resize(points.size());
    const WallPoints wall{points.data(), along.data(), static_cast<int>(points.size()), lightnum,
                          colors.data()};

    const float u0 = toFloat(seg.offset + sidedef->textureoffset);
    const float rowoffset = toFloat(sidedef->rowoffset);
    float worldtop = toFloat(front->ceilingheight);
    const float worldbottom = toFloat(front->floorheight);

    if (!back) {
        const int tex = R_Data().texturetranslation[sidedef->midtexture];
        const float ref = (line->flags & ML_DONTPEGBOTTOM)
                              ? worldbottom + static_cast<float>(R_TextureHeight(tex))
                              : worldtop;
        drawWall(tex, Blend3D::Opaque, wall, u0, worldbottom, worldtop, ref - worldtop + rowoffset);
        return;
    }

    const float worldhigh = toFloat(back->ceilingheight);
    const float worldlow = toFloat(back->floorheight);

    // Both ceilings are sky: no upper wall, the sky continues. (Another sky
    // than the main one fills the gap with its mark, as the main one shows
    // there by itself.)
    if (front->ceilingpic == R_Data().skyflatnum && back->ceilingpic == R_Data().skyflatnum) {
        if (worldhigh < worldtop)
            if (const int mark = skyMark(skyKeyOf(seg.frontsector, front, true)))
                drawSkyWall(wall, worldhigh, worldtop, mark);
        worldtop = worldhigh;
    }

    if (worldhigh < worldtop) {
        const int tex = R_Data().texturetranslation[sidedef->toptexture];
        const float ref = (line->flags & ML_DONTPEGTOP)
                              ? worldtop
                              : worldhigh + static_cast<float>(R_TextureHeight(tex));
        drawWall(tex, Blend3D::Opaque, wall, u0, worldhigh, worldtop, ref - worldtop + rowoffset);
    }
    if (worldlow > worldbottom) {
        const int tex = R_Data().texturetranslation[sidedef->bottomtexture];
        const float ref = (line->flags & ML_DONTPEGBOTTOM) ? worldtop : worldlow;
        drawWall(tex, Blend3D::Opaque, wall, u0, worldbottom, worldlow, ref - worldlow + rowoffset);
    }
    if (sidedef->midtexture) {
        // Masked middle texture: one texture height, inside the opening.
        const int tex = R_Data().texturetranslation[sidedef->midtexture];
        const auto h = static_cast<float>(R_TextureHeight(tex));
        const float openTop = std::min(toFloat(front->ceilingheight), worldhigh);
        const float openBottom = std::max(worldbottom, worldlow);
        const float ref = ((line->flags & ML_DONTPEGBOTTOM) ? openBottom + h : openTop) + rowoffset;
        const float zhigh = std::min(openTop, ref);
        const float zlow = std::max(openBottom, ref - h);
        const Blend3D blend =
            P_Level().boom && line->translucent ? Blend3D::Translucent : Blend3D::Masked;
        drawWall(tex, blend, wall, u0, zlow, zhigh, ref - zhigh);
    }
}

// A subsector's corners' light falloff (lightFalloff), shared by its floor
// and ceiling: worked out by the first of them drawn (drawSubsector clears it).
std::vector<float> g_planeFalloff;
bool g_planeFalloffReady = false;

void drawPlane(const SubsectorGeometry& geometry, const sector_t* sector, bool ceiling, int light)
{
    const float z = toFloat(ceiling ? sector->ceilingheight : sector->floorheight);
    if (ceiling ? g_frame.ez >= z : g_frame.ez <= z)
        return; // seen from behind
    const int pic = ceiling ? sector->ceilingpic : sector->floorpic;
    const bool sky = pic == R_Data().skyflatnum;
    if (sky && hwTest() == HwTest::NoSkyMask)
        return;
    Texture3D texture;
    const bool plain = hwTest() == HwTest::PlainFloors;
    if (plain)
        texture = {g_plainPixels, 16, 16};
    else if (!sky)
        texture = flatImage(pic)->texture;
    const Blend3D blend = sky ? Blend3D::DepthOnly : Blend3D::Opaque;
    const int lightnum = (light >> LIGHTSEGSHIFT) + g_frame.extralight;
    // Another sky than the main one: its surface marks the stencil.
    const int mark = sky ? skyMark(skyKeyOf(g_frame.realSector, sector, ceiling)) : 0;
    g_frame.renderer->setSkyMark(mark);

    // Boom's scrolled flats, ID24's turned ones.
    const float xoffs = toFloat(ceiling ? sector->ceiling_xoffs : sector->floor_xoffs);
    const float yoffs = toFloat(ceiling ? sector->ceiling_yoffs : sector->floor_yoffs);
    const angle_t rotation = ceiling ? sector->ceiling_rotation : sector->floor_rotation;
    const float rs = rotation ? toFloat(finesine[rotation >> ANGLETOFINESHIFT]) : 0.0f;
    const float rc = rotation ? toFloat(finecosine[rotation >> ANGLETOFINESHIFT]) : 1.0f;

    Vertex3D vertices[kMaxPolygonVertices];
    if (sky) {
        // Depth only: no texture or light (the hardware draws no colour).
        for (int i = 0; i < geometry.pieceCount; ++i) {
            const Piece& piece = g_pieces[geometry.firstPiece + i];
            for (int k = 0; k < piece.count; ++k) {
                const Point& p = g_points[piece.first + k];
                vertices[k] = vertex(0, 0, 0xffffffffu, p.x, p.y, z);
            }
            g_frame.renderer->drawPolygon(texture, blend, vertices, piece.count);
        }
        g_frame.renderer->setSkyMark(0);
        return;
    }
    if (!g_planeFalloffReady) {
        g_planeFalloff.clear();
        for (int i = 0; i < geometry.pieceCount; ++i) {
            const Piece& piece = g_pieces[geometry.firstPiece + i];
            for (int k = 0; k < piece.count; ++k) {
                const Point& p = g_points[piece.first + k];
                g_planeFalloff.push_back(lightFalloff(depthOf(p.x, p.y)));
            }
        }
        g_planeFalloffReady = true;
    }
    const float* falloff = g_planeFalloff.data();
    for (int i = 0; i < geometry.pieceCount; ++i) {
        const Piece& piece = g_pieces[geometry.firstPiece + i];
        for (int k = 0; k < piece.count; ++k, ++falloff) {
            const Point& p = g_points[piece.first + k];
            // Flats: u follows x, v follows -y, 64 units per repeat.
            float u = plain ? 0.0f : (p.x + xoffs) / 64.0f;
            float v = plain ? 0.0f : (yoffs - p.y) / 64.0f;
            if (rotation && !plain) {
                // (As the software renderer turns them.)
                u = (p.x * rc - p.y * rs + xoffs) / 64.0f;
                v = (yoffs - (p.x * rs + p.y * rc)) / 64.0f;
            }
            vertices[k] = vertex(u, v, lightColorOf(lightnum, *falloff), p.x, p.y, z);
        }
        g_frame.renderer->drawPolygon(texture, blend, vertices, piece.count);
        if (g_frame.fade && blend == Blend3D::Opaque)
            drawFog(g_frame.fade, texture, vertices, piece.count);
    }
    g_frame.renderer->setSkyMark(0);
}

const byte* spriteRemap(const mobj_t* thing)
{
    const byte* colormap = colormapRemap(R_SectorColormap(thing->subsector->sector));
    const byte* translation = R_ThingTranslation(thing);
    if (!translation)
        return colormap;
    if (!colormap)
        return translation;
    for (const CombinedRemap& c : g_combinedRemaps)
        if (c.colormap == colormap && c.translation == translation)
            return c.table;
    CombinedRemap& combined = g_combinedRemaps.emplace_back();
    combined.colormap = colormap;
    combined.translation = translation;
    for (int i = 0; i < 256; ++i)
        combined.table[i] = colormap[translation[i]];
    return combined.table;
}

void drawSprite(const mobj_t* thing, int lightnum)
{
    // (Between tics, FRAME RATE 60: part way along the last tic's move.)
    const InterpPlace place = R_InterpThing(thing);
    const float tx = toFloat(place.x);
    const float ty = toFloat(place.y);
    const float depth = depthOf(tx, ty);
    if (depth < 4.0f)
        return;

    const ThingPicture picture = R_ThingPicture(thing, place);
    if (picture.lump < 0)
        return;
    const int lump = picture.lump;
    const bool flip = picture.flip;

    const CachedImage* image = spriteImage(lump);
    const float left = -toFloat(spriteoffset[lump]);
    const float right = left + toFloat(spritewidth[lump]);
    float top = toFloat(place.z + spritetopoffset[lump]);
    float bottom = top - static_cast<float>(image->height);
    // Many pictures reach a few pixels below the thing's feet (a monster's,
    // an item's base). The software renderer draws them over the floor; here
    // the floor's depth would cut them off, so a thing standing on its
    // sector's floor is lifted until its picture's bottom is on it, as GL
    // ports do. (Not over Boom's deep water, whose visible floor is another
    // sector's.)
    const sector_t* sector = thing->subsector->sector;
    const float floor = toFloat(sector->floorheight);
    if (bottom < floor && sector->heightsec < 0 && std::fabs(toFloat(place.z) - floor) < 1.0f) {
        top += floor - bottom;
        bottom = floor;
    }
    const float uMax = static_cast<float>(image->width) / static_cast<float>(image->texture.width);
    const float vMax =
        static_cast<float>(image->height) / static_cast<float>(image->texture.height);
    const float uLeft = flip ? uMax : 0.0f;
    const float uRight = flip ? 0.0f : uMax;

    const float lx = tx + g_frame.rx * left;
    const float ly = ty + g_frame.ry * left;
    const float rx = tx + g_frame.rx * right;
    const float ry = ty + g_frame.ry * right;

    const bool shadow = (thing->flags & MF_SHADOW) != 0;
    // Boom's translucent things, ID24's translucent frames: two-thirds
    // the sprite, as the TRANMAP draws them (a frame's own table is not
    // followed: the hardware blends).
    const bool translucent =
        !shadow && ((thing->flags & MF_TRANSLUCENT) || thing->state->tranmap >= 0);
    std::uint32_t color;
    if (shadow)
        color = 0x60000000u; // dark, partly transparent
    else if (thing->frame & FF_FULLBRIGHT)
        color = 0xffffffffu;
    else
        color = lightColor(lightnum, depth);
    if (translucent)
        color = (color & 0xffffffu) | 0xa8000000u;

    DeferredSprite sprite{
        image->texture,
        spriteRemap(thing),
        {vertex(uLeft, 0, color, lx, ly, top), vertex(uRight, 0, color, rx, ry, top),
         vertex(uRight, vMax, color, rx, ry, bottom), vertex(uLeft, vMax, color, lx, ly, bottom)}};
    if (shadow || translucent) {
        sprite.depth = depth;
        g_translucent.push_back(sprite);
        return;
    }
    g_frame.renderer->setRemap(sprite.remap);
    g_frame.renderer->drawPolygon(sprite.texture, Blend3D::Masked, sprite.vertices, 4);
    if (const std::uint32_t fade =
            g_frame.fixedRemap ? 0 : fadeColor(R_SectorColormap(thing->subsector->sector)))
        drawFog(fade, sprite.texture, sprite.vertices, 4);
    g_frame.renderer->setRemap(g_frame.remap);
}

// Whether a seg reaches the hardware view (90 degrees, with a margin).
bool segInView(const seg_t& seg)
{
    const Point ends[2] = {{toFloat(seg.v1->x), toFloat(seg.v1->y)},
                           {toFloat(seg.v2->x), toFloat(seg.v2->y)}};
    float depth[2];
    float lateral[2];
    for (int i = 0; i < 2; ++i) {
        const float dx = ends[i].x - g_frame.ex;
        const float dy = ends[i].y - g_frame.ey;
        depth[i] = dx * g_frame.fx + dy * g_frame.fy;
        lateral[i] = dx * g_frame.rx + dy * g_frame.ry;
    }
    constexpr float kReach = 1.1f; // a little beyond 45 degrees each side
    if (depth[0] < 1.0f && depth[1] < 1.0f)
        return false; // behind
    if (lateral[0] > kReach * depth[0] && lateral[1] > kReach * depth[1])
        return false; // right of the view
    if (-lateral[0] > kReach * depth[0] && -lateral[1] > kReach * depth[1])
        return false; // left of the view
    return true;
}

int g_subsectorsDrawn = 0; // this frame, for the performance log

// HW TEST PROFILE: where the walk's time goes, by part (each part's own
// time, with the renderer calls it makes; HwFrameStats::walkPartMicros).
enum WalkPart
{
    kPartTree,   // the BSP walk and its box tests
    kPartRooms,  // a subsector's setup (colormap, heights, bounds)
    kPartFloors, // floors and ceilings
    kPartWalls,  // segs: their view span, occlusion and walls
    kPartThings, // sprites
    kPartSky,
    kWalkParts
};
struct WalkProfile
{
    bool on = false;
    int part = kPartTree;
    std::uint64_t mark = 0;
    std::uint32_t micros[kWalkParts] = {};
    int switches = 0;
};
WalkProfile g_walk;
static_assert(kWalkParts == std::size(HwFrameStats{}.walkPartMicros));

void walkSwitch(int part)
{
    const std::uint64_t now = platform::system().microseconds();
    g_walk.micros[g_walk.part] += static_cast<std::uint32_t>(now - g_walk.mark);
    g_walk.mark = now;
    g_walk.part = part;
    ++g_walk.switches;
}

// The part timed while it lives (nothing when not profiling).
class WalkScope
{
public:
    explicit WalkScope(int part)
    {
        if (!g_walk.on)
            return;
        saved_ = g_walk.part;
        walkSwitch(part);
    }
    ~WalkScope()
    {
        if (saved_ >= 0)
            walkSwitch(saved_);
    }
    WalkScope(const WalkScope&) = delete;
    WalkScope& operator=(const WalkScope&) = delete;

private:
    int saved_ = -1;
};

void drawSubsector(int num)
{
    WalkScope rooms(kPartRooms);
    ++g_subsectorsDrawn;
    const subsector_t& sub = P_Level().subsectors[num];
    sector_t* const real = sub.sector;
    sector_t* sector = real;
    // Boom maps: as the view sees it (deep water), its planes' lights.
    int floorlight = real->lightlevel;
    int ceilinglight = real->lightlevel;
    if (P_Level().boom) {
        static sector_t temp;
        sector = R_FakeFlat(real, &temp, &floorlight, &ceilinglight, false);
    }

    // Its colormap: an ID24 tint, or the view's (Boom's 242).
    g_frame.remap = colormapRemap(R_SectorColormap(real));
    g_frame.fade = g_frame.fixedRemap ? 0 : fadeColor(R_SectorColormap(real));
    g_frame.realSector = real;
    g_frame.renderer->setRemap(g_frame.remap);

    const SubsectorGeometry& geometry = g_subsectorGeometry[num];
    // Heights: the sector's, and its neighbours' where walls step to them
    // (an upper or lower wall reaches the other side's ceiling or floor).
    float minZ = std::min(toFloat(sector->floorheight), toFloat(real->floorheight));
    float maxZ = std::max(toFloat(sector->ceilingheight), toFloat(real->ceilingheight));
    for (int i = 0; i < sub.numlines; ++i) {
        if (const sector_t* back = P_Level().segs[sub.firstline + i].backsector) {
            minZ = std::min({minZ, toFloat(back->floorheight), toFloat(back->ceilingheight)});
            maxZ = std::max({maxZ, toFloat(back->floorheight), toFloat(back->ceilingheight)});
        }
    }
    const platform::Bounds3D bounds{geometry.minX, geometry.minY, minZ - 1,
                                    geometry.maxX, geometry.maxY, maxZ + 1};
    g_frame.renderer->setBounds(&bounds);
    g_planeFalloffReady = false;
    {
        WalkScope floors(kPartFloors);
        drawPlane(geometry, sector, false, floorlight);
        drawPlane(geometry, sector, true, ceilinglight);
    }

    WalkScope walls(kPartWalls);
    for (int i = 0; i < sub.numlines; ++i) {
        const seg_t& seg = P_Level().segs[sub.firstline + i];
        int x1;
        int x2;
        const bool occlusion = hwTest() != HwTest::NoOcclusion;
        if (!columnSpanOf(vertexAngle(seg.v1), vertexAngle(seg.v2), x1, x2)) {
            // Doom's angle test puts it outside its view, which is narrower
            // than the hardware's: draw it if it reaches the hardware view,
            // without letting it hide anything.
            if (segInView(seg))
                drawSeg(seg);
            continue;
        }
        if (occlusion && columnsHidden(x1, x2))
            continue;
        // Seen, so the automap shows it: as R_StoreWallRange marks it for
        // the software view, only walls in Doom's view and not hidden.
        seg.linedef->flags |= ML_MAPPED;
        drawSeg(seg);
        const sector_t* back = seg.backsector;
        if (back && P_Level().boom) {
            static sector_t temp;
            back = R_FakeFlat(seg.backsector, &temp, nullptr, nullptr, true);
        }
        if (occlusion && (!back || back->ceilingheight <= sector->floorheight ||
                          back->floorheight >= sector->ceilingheight))
            markColumnsSolid(x1, x2);
    }
    g_frame.renderer->setBounds(nullptr); // things reach beyond the subsector

    // Things, once per sector per frame.
    WalkScope things(kPartThings);
    if (real->validcount != R_ValidCount()) {
        real->validcount = R_ValidCount();
        // (Boom: between the floor and ceiling lights.)
        const int light = P_Level().boom ? (floorlight + ceilinglight) / 2 : sector->lightlevel;
        const int lightnum = (light >> LIGHTSEGSHIFT) + g_frame.extralight;
        for (const mobj_t* thing = real->thinglist; thing; thing = thing->snext)
            drawSprite(thing, lightnum);
    }
}

// Front to back; nodes whose bounding box lies outside the view are skipped.
void drawNode(int num)
{
    while (!(num & NF_SUBSECTOR)) {
        node_t* node = &P_Level().nodes[num];
        const int side = R_PointOnSide(R_View().view.x, R_View().view.y, node);
        const bool occlusion = hwTest() != HwTest::NoOcclusion;
        // The near side is always walked (R_RenderBSPNode); only the far side
        // can be hidden behind what the near side drew.
        const NodeBox* boxes = &g_nodeBoxes[static_cast<std::size_t>(num) * 2];
        if (boxVisible(boxes[side].data()))
            drawNode(node->children[side]);
        if (!boxVisible(boxes[side ^ 1].data()) ||
            (occlusion && !boxUnoccluded(boxes[side ^ 1].data())))
            return;
        num = node->children[side ^ 1];
    }
    drawSubsector(num == -1 ? 0 : num & ~NF_SUBSECTOR);
}


void drawSkyLayer(const CachedImage* image, angle_t skyangle, bool flip, const SkyLayer& layer,
                  int mark)
{
    const auto tw = static_cast<float>(image->texture.width);
    const auto th = static_cast<float>(image->texture.height);
    // Sky columns: 1024 per full turn (ANGLETOSKYSHIFT), decreasing to the
    // right; the left edge of the view is its half angle (45 degrees on the
    // classic screen) left of the view angle (mirrored, increasing). A layer
    // scrolls by its offset and takes xscale texture columns per sky column.
    const angle_t half = viewHalfAngle();
    const angle_t left =
        skyangle + half + (static_cast<angle_t>(layer.xoffset) << (ANGLETOSKYSHIFT - FRACBITS));
    const auto viewColumns = static_cast<float>(half >> (ANGLETOSKYSHIFT - 1));
    const auto leftColumn = static_cast<float>((flip ? ~left : left) >> ANGLETOSKYSHIFT);
    const float rightColumn = flip ? leftColumn + viewColumns : leftColumn - viewColumns;
    const float xscale = toFloat(layer.xscale);
    // Rows: texturemid at the view centre, scaled like the software sky.
    const float scale = static_cast<float>(ORIGWIDTH) / static_cast<float>(R_View().nonwidewidth) *
                        toFloat(layer.yscale);
    const float centre = static_cast<float>(R_View().viewheight) / 2;
    const float mid = toFloat(layer.mid + layer.yoffset);
    const float top = mid - centre * scale;
    const float bottom = mid + (static_cast<float>(R_View().viewheight) - centre) * scale;
    g_frame.renderer->drawBackground(image->texture, leftColumn * xscale / tw, top / th,
                                     rightColumn * xscale / tw, bottom / th, layer.masked, mark);
}

// Draws the sky `key` names (see skyKeyOf); mark: only where its surfaces
// show (0: the main sky, everywhere).
void drawSkyOf(int key, int mark)
{
    if (key > 0) {
        const SkyTransfer sky = R_SkyTransfer(key - 1);
        const SkyLayer layer{sky.texture, sky.rowOffset - 28 * FRACUNIT, 0, 0, FRACUNIT, FRACUNIT,
                             false};
        drawSkyLayer(wallImage(sky.texture),
                     R_View().view.angle + static_cast<angle_t>(sky.columnOffset), sky.flip, layer,
                     mark);
        return;
    }
    SkyLayer layers[2];
    const int count = R_SkyLayers(key < 0 ? -key - 1 : R_Data().skytexture, layers);
    for (int i = 0; i < count; ++i)
        drawSkyLayer(layers[i].masked ? skyForegroundImage(layers[i].texture)
                                      : wallImage(layers[i].texture),
                     R_View().view.angle, false, layers[i], mark);
}

void drawSky()
{
    drawSkyOf(mainSkyKey(), 0);
}

// The other skies the scene showed, each where its surfaces still show.
void drawOtherSkies()
{
    for (int mark = 1; mark <= g_otherSkyCount; ++mark)
        drawSkyOf(g_otherSkies[mark], mark);
}

// The hardware's side of ViewRenderer (r_renderer.h).
class HardwareRenderer final : public ViewRenderer
{
public:
    // Picks the see-through index and sizes the caches.
    void init() override;
    // Builds the level's geometry and its first images.
    void levelLoaded() override;
    // The texture's image is converted again when next drawn.
    void textureChanged(int texture) override;

    // Keeps the see-through index out of the frame's 2D drawing (HUD
    // patches, weapon sprites) when this draws the view; lets go of the
    // last scene's images either way.
    void beginFrame(bool draws) override;
    // The scene by the hardware, then the weapon sprites in software.
    void drawView(player_t* player) override;

    // The last frame's view, if it was a scene: drawn in software into the
    // indexed frame, or black after a level change.
    void prepareWipe(player_t* player) override;
    // The see-through index to its twin: the screen melting away was drawn
    // without care for it.
    const byte* wipeRemap() const override { return g_keyRemap; }
    void redrawUnderWipe(player_t* player) override;
};

} // namespace

ViewRenderer& R_HardwareRenderer()
{
    static HardwareRenderer renderer;
    return renderer;
}

void HardwareRenderer::init()
{
    chooseTransparentIndex();
    // PlainFloors colour: the palette's closest to a mid grey.
    const auto* pal = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    int grey = 0;
    int best = INT_MAX;
    for (int i = 0; i < 256; ++i) {
        const int d = std::abs(pal[i * 3] - 120) + std::abs(pal[i * 3 + 1] - 120) +
                      std::abs(pal[i * 3 + 2] - 120);
        if (i != g_key && d < best) {
            best = d;
            grey = i;
        }
    }
    std::memset(g_plainPixels, grey, sizeof(g_plainPixels));
    g_walls.assign(R_TextureCount(), {});
    g_skyForegrounds.assign(R_TextureCount(), {});
    g_flats.assign(R_FlatCount(), {});
    g_sprites.assign(R_SpriteLumpCount(), {});
}

int R_HardwareKeptLevels(const std::string& game)
{
    return DC_CountKept(game, "GEO");
}

void HardwareRenderer::textureChanged(int texture)
{
    if (texture >= 0 && static_cast<std::size_t>(texture) < g_walls.size())
        g_walls[static_cast<std::size_t>(texture)].changed = true;
}

static bool g_geometryOnly = false; // (R_KeepGeometryOnly)

void R_HardwareGeometryOnly()
{
    g_geometryOnly = true;
}

void HardwareRenderer::levelLoaded()
{
    ++g_levelLoads;
    g_geometryValid = false;
    g_geometryTooBig = false;
    if (g_geometryOnly) {
        if (platform::renderer3d())
            buildGeometry();
        return;
    }
    if (!M_Settings().video_hardware || !platform::renderer3d())
        return;
    // Now, while the level loads, rather than on the first frame drawn in
    // hardware (after the screen wipe, where it showed as a pause): the
    // level geometry, and the images of the walls, floors and things there
    // at the start.
    auto& clock = platform::system();
    const std::uint64_t start = clock.microseconds();
    buildGeometry();
    if (g_geometryTooBig)
        return;

    g_skyLine = -1;
    for (const sector_t& sector : P_Level().sectors)
        if (sector.skyline >= 0 && sector.ceilingpic == R_Data().skyflatnum) {
            g_skyLine = sector.skyline;
            break;
        }
    // A flat's sky (ID24) when no sector shows the level's.
    g_skyTexture = -1;
    bool levelSky = false;
    for (const sector_t& sector : P_Level().sectors) {
        if (sector.ceilingpic != R_Data().skyflatnum && sector.floorpic != R_Data().skyflatnum)
            continue;
        const int sky = sector.ceilingsky >= 0 ? sector.ceilingsky : sector.floorsky;
        if (sky < 0)
            levelSky = true;
        else if (g_skyTexture < 0)
            g_skyTexture = sky;
    }
    if (levelSky)
        g_skyTexture = -1;

    std::vector<char> textures(R_TextureCount());
    for (const side_t& side : P_Level().sides)
        for (int tex : {side.toptexture, side.midtexture, side.bottomtexture})
            textures[tex] = 1;
    P_MarkAnimatedTextures(textures);
    textures[R_Data().skytexture] = 1;
    std::vector<char> flats(R_FlatCount());
    for (const sector_t& sector : P_Level().sectors)
        flats[sector.floorpic] = flats[sector.ceilingpic] = 1;
    P_MarkAnimatedFlats(flats);

    const std::uint64_t imagesStart = clock.microseconds();
    // Each kind's time and Memory Stick reads (the log's breakdown).
    struct Part
    {
        int images = 0;
        std::uint64_t micros = 0;
        std::uint32_t reads = 0;
        std::uint64_t bytes = 0;
    };
    Part parts[3]; // walls, flats, sprites
    std::uint64_t partStart = imagesStart;
    WadReadStats partReads = W_ReadStats();
    auto endPart = [&](Part& part) {
        const std::uint64_t now = clock.microseconds();
        const WadReadStats reads = W_ReadStats();
        part.micros = now - partStart;
        part.reads = reads.reads - partReads.reads;
        part.bytes = reads.bytes - partReads.bytes;
        partStart = now;
        partReads = reads;
    };
    // Prepared while the zone has room, kept cached (not locked: the first
    // frame locks what it draws), so a small zone (the PSP-1000's 13 MB)
    // is not filled before the level plays: the rest are made as they
    // come into view, and the cache gives way to what the level needs.
    auto room = []() { return Z_FreeMemory() >= kPrepareRoom; };
    int images = 0;
    for (int tex = 1; tex < static_cast<int>(textures.size()) && room(); ++tex)
        if (textures[tex]) {
            wallImage(tex);
            I_BusyTick();
            ++images;
            ++parts[0].images;
        }
    endPart(parts[0]);
    for (int flat = 0; flat < static_cast<int>(flats.size()) && room(); ++flat)
        if (flats[flat] && flat != R_Data().skyflatnum) {
            flatImageOf(flat);
            I_BusyTick();
            ++images;
            ++parts[1].images;
        }
    endPart(parts[1]);
    std::vector<char> sprites(static_cast<std::size_t>(numsprites));
    for (const mobj_t* mo : P_Mobjs())
        sprites[mo->sprite] = 1;
    for (std::size_t i = 0; i < sprites.size() && room(); ++i) {
        if (!sprites[i])
            continue;
        const spritedef_t& def = R_Data().sprites[i];
        for (int f = 0; f < def.numframes; ++f)
            for (int r = 0; r < (def.spriteframes[f].rotate < 0 ? 0
                                 : def.spriteframes[f].rotate   ? 8
                                                                : 1);
                 ++r) {
                spriteImage(def.spriteframes[f].lump[r]);
                I_BusyTick();
                ++images;
                ++parts[2].images;
            }
    }
    endPart(parts[2]);
    unlockImages();
    // (The geometry lives outside the zone: on the PSP, in the heap left.)
    auto bytes = [](const auto& v) { return v.capacity() * sizeof(v[0]); };
    const std::size_t geometry = bytes(g_points) + bytes(g_pieces) + bytes(g_subsectorGeometry) +
                                 bytes(g_segPoints) + bytes(g_segPointFirst) + bytes(g_nodeBoxes);
    const std::uint64_t end = clock.microseconds();
    std::size_t imageBytes = 0;
    for (const std::vector<CachedImage>* kind : {&g_walls, &g_flats, &g_sprites})
        for (const CachedImage& image : *kind)
            if (image.block)
                imageBytes += static_cast<std::size_t>(image.texture.width) *
                              std::max(image.texture.height, platform::kTextureMinRows);
    I_Printf("hw: level prepared in %d ms (%d images of %zu KiB, %zu KiB of geometry): polygons "
             "%d ms, edges %d ms, boxes %d ms, images %d ms\n",
             static_cast<int>((end - start) / 1000), images, imageBytes / 1024, geometry / 1024,
             g_prepareTimes.polygons, g_prepareTimes.edges, g_prepareTimes.boxes,
             static_cast<int>((end - imagesStart) / 1000));
    static const char* const kParts[] = {"walls", "flats", "sprites"};
    std::string line;
    for (int i = 0; i < 3; ++i) {
        char text[96];
        std::snprintf(text, sizeof text, "%s%d %s %u ms (%u reads, %u KiB)", i ? ", " : "",
                      parts[i].images, kParts[i], static_cast<unsigned>(parts[i].micros / 1000),
                      static_cast<unsigned>(parts[i].reads),
                      static_cast<unsigned>(parts[i].bytes / 1024));
        line += text;
    }
    I_Printf("hw: images: %s\n", line.c_str());
    // -imagehash: every image prepared, as the graphics chip takes it (a
    // change to how they are made checked to make the same).
    if (M_CheckParm("-imagehash")) {
        Fnv h;
        for (const std::vector<CachedImage>* kind : {&g_walls, &g_flats, &g_sprites})
            for (const CachedImage& image : *kind)
                if (image.block)
                    h.add(image.texture.pixels,
                          static_cast<std::size_t>(image.texture.width) * image.texture.height);
        I_Printf("hw: image digest %08x\n", static_cast<unsigned>(h.value() ^ (h.value() >> 32)));
    }
}

bool R_HardwareDraws()
{
    // -hardware keeps hardware rendering on in a logging run (tests of the
    // hardware path compare only the game-logic hashes).
    static const bool forced = M_CheckParm("-hardware") != 0;
    return M_Settings().video_hardware && platform::renderer3d() != nullptr && !g_geometryTooBig &&
           (forced || !SL_NeedsSoftwareFrames());
}

void HardwareRenderer::prepareWipe(player_t* player)
{
    if (!g_frameHasScene)
        return;
    g_frameHasScene = false;
    prepareHud(false);
    if (g_geometryValid && g_sceneLevel == g_levelLoads) {
        // Same level: draw the view the scene showed, in software.
        R_RenderPlayerView(player);
        return;
    }
    for (int y = 0; y < R_View().viewheight; ++y)
        std::memset(screens[0] + (R_View().viewwindowy + y) * SCREENWIDTH + R_View().viewwindowx,
                    g_black, R_View().scaledviewwidth);
}

void HardwareRenderer::beginFrame(bool draws)
{
    if (!draws)
        g_frameHasScene = false;
    // The previous scene has been presented: its images may be purged.
    unlockImages();
    prepareHud(draws);
}

namespace {

// The scene: the hardware-drawn part of the view.
void drawScene(player_t* player)
{
    g_sceneLevel = g_levelLoads;
    platform::Renderer3D* renderer = platform::renderer3d();
    auto& clock = platform::system();
    const std::uint64_t start = clock.microseconds();
    R_SetupFrame(player);
    const float grid = hwTest() == HwTest::FineFloors ? kFineGrid : kLightGrid;
    if (!g_geometryValid || grid != g_grid)
        buildGeometry();
    ++g_scene;

    const float angle = static_cast<float>(R_View().view.angle) * (6.28318530718f / 4294967296.0f);
    g_frame.renderer = renderer;
    g_frame.ex = toFloat(R_View().view.x);
    g_frame.ey = toFloat(R_View().view.y);
    g_frame.ez = toFloat(R_View().view.z);
    g_frame.fx = std::cos(angle);
    g_frame.fy = std::sin(angle);
    g_frame.rx = g_frame.fy;
    g_frame.ry = -g_frame.fx;
    g_frame.extralight = R_View().view.extralight;
    g_frame.fixedRemap = R_View().view.fixedcolormap;


    platform::Camera3D camera;
    camera.x = g_frame.ex;
    camera.y = g_frame.ey;
    camera.z = g_frame.ez;
    camera.angle = angle;
    // Doom's 90 degree field of view across the classic screen's width (a
    // widescreen view is wider at the same scale).
    const auto classic = static_cast<float>(R_View().nonwidewidth);
    camera.scaleX = classic / static_cast<float>(R_View().scaledviewwidth);
    camera.scaleY = classic / static_cast<float>(R_View().viewheight);
    g_wide = viewHalfAngle() + ANG45 / 45;
    camera.nearZ = 8.0f;
    camera.farZ = 65536.0f;
    camera.windowX = R_View().viewwindowx;
    camera.windowY = R_View().viewwindowy;
    camera.windowWidth = R_View().scaledviewwidth;
    camera.windowHeight = R_View().viewheight;
    camera.drawAfterRecording = hwTest() == HwTest::GeAfter;
    camera.profile = hwTest() == HwTest::Profile;

    g_solidColumns.assign(kColumns, 0);
    ++g_angleFrame;
    if (g_vertexAngle.size() != static_cast<std::size_t>(P_Level().vertexes.size())) {
        g_vertexAngle.assign(static_cast<std::size_t>(P_Level().vertexes.size()), 0);
        g_vertexAngleFrame.assign(g_vertexAngle.size(), g_angleFrame - 1);
    }
    renderer->beginScene(camera, g_key);
    if (hwTest() == HwTest::NoDraw)
        g_frame.renderer = &g_nullRenderer;
    if (hwTest() == HwTest::PlainFloors && !g_plainWritten) {
        renderer->textureWritten({g_plainPixels, 16, 16}, false);
        g_plainWritten = true;
    }
    g_combinedRemaps.clear();
    // The sky has the view's colormap (Boom's 242), not the fixed one.
    g_frame.remap = R_FrameColormap() == R_Data().colormaps ? nullptr : R_FrameColormap();
    g_frame.renderer->setRemap(g_frame.remap);
    // No NetUpdate() while the scene is open (the software renderer polls
    // input mid-frame): it can run menu actions that open a system dialog,
    // which needs the graphics hardware for its own frames.
    g_subsectorsDrawn = 0;
    const std::uint64_t walkStart = clock.microseconds();
    g_otherSkyCount = 0;
    g_walk = {};
    g_walk.on = hwTest() == HwTest::Profile;
    g_walk.mark = clock.microseconds();
    g_walk.part = kPartSky;
    drawSky();
    if (g_walk.on)
        walkSwitch(kPartTree);
    if (P_Level().nodes.size() == 0)
        drawSubsector(0);
    else
        drawNode(P_Level().nodes.size() - 1);
    if (g_walk.on)
        walkSwitch(kPartSky);
    // (The sky has the view's colormap again.)
    g_frame.renderer->setRemap(
        g_frame.remap = R_FrameColormap() == R_Data().colormaps ? nullptr : R_FrameColormap());
    drawOtherSkies();
    if (g_walk.on)
        walkSwitch(kPartTree);
    const std::uint64_t spritesStart = clock.microseconds();
    std::stable_sort(
        g_translucent.begin(), g_translucent.end(),
        [](const DeferredSprite& a, const DeferredSprite& b) { return a.depth > b.depth; });
    for (const DeferredSprite& sprite : g_translucent) {
        g_frame.renderer->setRemap(sprite.remap);
        g_frame.renderer->drawPolygon(sprite.texture, Blend3D::Translucent, sprite.vertices, 4);
    }
    g_translucent.clear();
    const std::uint64_t submitStart = clock.microseconds();
    renderer->endScene();
    const std::uint64_t end = clock.microseconds();

    const platform::Renderer3D::Stats drawn = renderer->takeStats();
    HwFrameStats frame;
    frame.setupMicros = static_cast<std::uint32_t>(walkStart - start);
    frame.walkMicros = static_cast<std::uint32_t>(spritesStart - walkStart);
    frame.spritesMicros = static_cast<std::uint32_t>(submitStart - spritesStart);
    frame.submitMicros = static_cast<std::uint32_t>(end - submitStart);
    frame.subsectors = g_subsectorsDrawn;
    frame.polygons = drawn.polygons;
    frame.dropped = drawn.dropped;
    frame.clipped = drawn.clipped;
    frame.vertices = drawn.vertices;
    frame.testMicros = drawn.testMicros;
    frame.clipMicros = drawn.clipMicros;
    frame.emitMicros = drawn.emitMicros;
    for (int i = 0; i < kWalkParts; ++i)
        frame.walkPartMicros[i] = g_walk.micros[i];
    frame.walkSwitches = g_walk.switches;
    PERF_AddHwFrame(frame);
}

} // namespace

void HardwareRenderer::drawView(player_t* player)
{
    drawScene(player);

    // The view window of the indexed frame shows the scene; the weapon is
    // drawn over it in software.
    for (int y = 0; y < R_View().viewheight; ++y)
        std::memset(screens[0] + (R_View().viewwindowy + y) * SCREENWIDTH + R_View().viewwindowx,
                    g_key, R_View().scaledviewwidth);
    if (!R_View().viewangleoffset) {
        // Partial invisibility: the weapon darkens the scene behind it (the
        // software fuzz would read the frame, which holds no scene here).
        void (*fuzz)() = fuzzcolfunc;
        fuzzcolfunc = [] {
            g_shadeDrawn = true;
            R_DrawShadeColumn(static_cast<byte>(g_shade));
        };
        g_shadeDrawn = false;
        R_DrawPlayerSprites();
        fuzzcolfunc = fuzz;
        if (g_shadeDrawn)
            platform::renderer3d()->setShadeIndex(g_shade);
    }
    g_frameHasScene = true;
}

void HardwareRenderer::redrawUnderWipe(player_t* player)
{
    beginFrame(true);
    drawScene(player);
    g_frameHasScene = true;
}

int R_HardwareKey()
{
    return g_key;
}

} // namespace engine
