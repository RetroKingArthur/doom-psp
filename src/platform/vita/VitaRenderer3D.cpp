// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaRenderer3D.h"

#include "Gxm.h"
#include "VitaVideo.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vita {

namespace {

using platform::Blend3D;
using platform::Vertex3D;

// The textures' pool (GPU memory, for good): a big level's walls, floors
// and sprites, with room to spare.
constexpr std::size_t kPoolBytes = 48u * 1024 * 1024;
constexpr std::size_t kPoolAlign = 64;
// Kept vertices' pool: a big level's walls and floors (Legacy of Rust's
// MAP13: some 2 MB), with room for what moves to be built again.
constexpr std::size_t kKeptBytes = 16u * 1024 * 1024;

// The 3D view's shaders. The vertex: Vertex3D as it is (u, v, colour,
// position); the camera's matrix as four rows; DRAW DISTANCE's fog as a
// factor, 1 near, 0 (black) at the far end.
constexpr char kWorldVertex[] = R"(
void main(float2 aTexcoord, float4 aColor, float3 aPosition,
          uniform float4 uRowX, uniform float4 uRowY, uniform float4 uRowZ, uniform float4 uRowW,
          uniform float4 uFog, uniform float4 uLight,
          out float4 oPosition : POSITION,
          out float2 oTexcoord : TEXCOORD0,
          out float4 oColor : COLOR,
          out float oFog : TEXCOORD1,
          out float2 oLight : TEXCOORD2)
{
	float4 p = float4(aPosition, 1.0);
	oPosition = float4(dot(uRowX, p), dot(uRowY, p), dot(uRowZ, p), dot(uRowW, p));
	oTexcoord = aTexcoord;
	oColor = aColor;
	oFog = 1.0 - saturate((oPosition.w - uFog.x) * uFog.y) * uFog.z;
	oLight = float2(uLight.x, oPosition.w);
}
)";
// Opaque: the texel times the light.
constexpr char kWorldFragment[] = R"(
float4 main(float2 vTexcoord : TEXCOORD0, float4 vColor : COLOR, float vFog : TEXCOORD1,
            float2 vLight : TEXCOORD2, uniform sampler2D uTexture) : COLOR
{
	float4 c = tex2D(uTexture, vTexcoord) * vColor;
	float level = clamp(vLight.x - 1280.0 / max(vLight.y, 1.0), 0.0, 31.0);
	c.rgb = c.rgb * ((1.0 - level * (1.0 / 32.0)) * vFog);
	return c;
}
)";
// Masked and translucent: the see-through texels left out.
constexpr char kMaskedFragment[] = R"(
float4 main(float2 vTexcoord : TEXCOORD0, float4 vColor : COLOR, float vFog : TEXCOORD1,
            float2 vLight : TEXCOORD2, uniform sampler2D uTexture) : COLOR
{
	float4 t = tex2D(uTexture, vTexcoord);
	if (t.a < 0.5)
		discard;
	float4 c = t * vColor;
	float level = clamp(vLight.x - 1280.0 / max(vLight.y, 1.0), 0.0, 31.0);
	c.rgb = c.rgb * ((1.0 - level * (1.0 / 32.0)) * vFog);
	return c;
}
)";
// A fog pass: the vertex colour where the texture is (added).
constexpr char kFogFragment[] = R"(
float4 main(float2 vTexcoord : TEXCOORD0, float4 vColor : COLOR, float vFog : TEXCOORD1,
            uniform sampler2D uTexture) : COLOR
{
	float4 t = tex2D(uTexture, vTexcoord);
	if (t.a < 0.5)
		discard;
	return float4(vColor.rgb * vFog, 1.0);
}
)";
// Depth only: no colour written (the blend's mask), the depth and stencil.
constexpr char kDepthFragment[] = R"(
float4 main(float2 vTexcoord : TEXCOORD0) : COLOR
{
	return float4(0.0, 0.0, 0.0, 0.0);
}
)";

// The order a window's draws go in: depth-only surfaces (sky marks) first,
// then opaque, masked, fog over what it fogs, translucent last.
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

SceGxmVertexAttribute attribute(const SceGxmProgram* program, const char* name,
                                std::uint16_t offset, SceGxmAttributeFormat format,
                                std::uint8_t components)
{
    SceGxmVertexAttribute a{};
    a.streamIndex = 0;
    a.offset = offset;
    a.format = format;
    a.componentCount = components;
    a.regIndex = static_cast<std::uint16_t>(
        sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(program, name)));
    return a;
}

} // namespace

// ---------------------------------------------------------------------------
// The texture pool
// ---------------------------------------------------------------------------

bool VitaRenderer3D::TexturePool::init()
{
    base_ = static_cast<std::uint8_t*>(Gxm::instance().mapBlock(kPoolBytes));
    if (!base_)
        return false;
    size_ = kPoolBytes;
    free_.clear();
    free_[0] = size_;
    return true;
}

bool VitaRenderer3D::TexturePool::allocate(std::size_t bytes, std::size_t& offset)
{
    for (auto it = free_.begin(); it != free_.end(); ++it) {
        if (it->second < bytes)
            continue;
        offset = it->first;
        const std::size_t left = it->second - bytes;
        free_.erase(it);
        if (left)
            free_[offset + bytes] = left;
        held_ += bytes;
        return true;
    }
    return false;
}

void VitaRenderer3D::TexturePool::release(std::size_t offset, std::size_t bytes)
{
    held_ -= bytes;
    auto next = free_.lower_bound(offset);
    // Merged with the free piece after it, and the one before.
    if (next != free_.end() && offset + bytes == next->first) {
        bytes += next->second;
        next = free_.erase(next);
    }
    if (next != free_.begin()) {
        auto before = std::prev(next);
        if (before->first + before->second == offset) {
            before->second += bytes;
            return;
        }
    }
    free_[offset] = bytes;
}

bool VitaRenderer3D::TexturePool::evict(std::size_t bytes)
{
    // (Only what no frame the GPU may still draw has used.)
    std::vector<std::pair<unsigned, const std::uint8_t*>> idle;
    for (const auto& [pixels, entry] : entries_)
        if (entry.used + Gxm::kFrames <= frame_)
            idle.emplace_back(entry.used, pixels);
    std::sort(idle.begin(), idle.end());
    for (const auto& [used, pixels] : idle) {
        const Entry& entry = entries_[pixels];
        release(entry.offset, entry.bytes);
        entries_.erase(pixels);
        for (const auto& [offset, size] : free_)
            if (size >= bytes)
                return true;
    }
    return false;
}

VitaRenderer3D::TexturePool::Entry* VitaRenderer3D::TexturePool::find(const std::uint8_t* pixels)
{
    const auto it = entries_.find(pixels);
    return it == entries_.end() ? nullptr : &it->second;
}

VitaRenderer3D::TexturePool::Entry*
VitaRenderer3D::TexturePool::write(const platform::Texture3D& texture)
{
    if (!base_ || !texture.pixels || texture.width <= 0 || texture.height <= 0)
        return nullptr;
    // The copy before (the GPU may draw from it a frame or two yet).
    if (const auto it = entries_.find(texture.pixels); it != entries_.end()) {
        retired_.push_back({it->second.offset, it->second.bytes, frame_});
        entries_.erase(it);
    }
    const std::size_t bytes =
        (static_cast<std::size_t>(texture.width) * texture.height + kPoolAlign - 1) &
        ~(kPoolAlign - 1);
    std::size_t offset = 0;
    if (!allocate(bytes, offset) && !(evict(bytes) && allocate(bytes, offset)))
        return nullptr;
    Entry& entry = entries_[texture.pixels];
    entry.offset = offset;
    entry.bytes = bytes;
    entry.data = base_ + offset;
    entry.width = texture.width;
    entry.height = texture.height;
    entry.used = frame_;
    std::memcpy(entry.data, texture.pixels,
                static_cast<std::size_t>(texture.width) * texture.height);
    return &entry;
}

void VitaRenderer3D::TexturePool::collect(unsigned frame)
{
    frame_ = frame;
    std::size_t kept = 0;
    for (const Retired& r : retired_) {
        if (r.frame + Gxm::kFrames <= frame)
            release(r.offset, r.bytes);
        else
            retired_[kept++] = r;
    }
    retired_.resize(kept);
}

// ---------------------------------------------------------------------------
// The kept vertices' pool
// ---------------------------------------------------------------------------

bool VitaRenderer3D::KeptPool::init()
{
    base_ = static_cast<Vertex3D*>(Gxm::instance().mapBlock(kKeptBytes));
    units_ = base_ ? static_cast<std::uint32_t>(kKeptBytes / (sizeof(Vertex3D) * kUnit)) : 0;
    used_ = 0;
    return base_ != nullptr;
}

Vertex3D* VitaRenderer3D::KeptPool::take(int count)
{
    if (!base_ || restarting_ || count <= 0)
        return nullptr;
    const auto units = static_cast<std::uint32_t>((count + kUnit - 1) / kUnit);
    std::uint32_t at = 0;
    if (const auto it = free_.find(units); it != free_.end() && !it->second.empty()) {
        at = it->second.back();
        it->second.pop_back();
    } else if (used_ + units <= units_) {
        at = used_;
        used_ += units;
    } else {
        return nullptr;
    }
    return base_ + static_cast<std::size_t>(at) * kUnit;
}

void VitaRenderer3D::KeptPool::release(const Vertex3D* kept, int count, unsigned frame)
{
    if (!base_ || !kept || restarting_)
        return; // (all let go already)
    const auto at = static_cast<std::uint32_t>((kept - base_) / kUnit);
    const auto units = static_cast<std::uint32_t>((count + kUnit - 1) / kUnit);
    retired_.push_back({at, units, frame});
}

void VitaRenderer3D::KeptPool::releaseAll(unsigned frame)
{
    free_.clear();
    retired_.clear();
    restarting_ = true;
    restartFrame_ = frame;
}

void VitaRenderer3D::KeptPool::collect(unsigned frame)
{
    frame_ = frame;
    if (restarting_ && restartFrame_ + Gxm::kFrames <= frame) {
        restarting_ = false;
        used_ = 0;
    }
    std::size_t left = 0;
    for (const Retired& r : retired_) {
        if (r.frame + Gxm::kFrames <= frame)
            free_[r.units].push_back(r.at);
        else
            retired_[left++] = r;
    }
    retired_.resize(left);
}

// ---------------------------------------------------------------------------
// The renderer
// ---------------------------------------------------------------------------

bool VitaRenderer3D::makePrograms()
{
    Gxm& gxm = Gxm::instance();
    const SceGxmShaderPatcherId vertexId = gxm.program("world_v", kWorldVertex);
    const SceGxmShaderPatcherId worldId = gxm.program("world_f", kWorldFragment);
    const SceGxmShaderPatcherId maskedId = gxm.program("world_masked_f", kMaskedFragment);
    const SceGxmShaderPatcherId fogId = gxm.program("world_fog_f", kFogFragment);
    const SceGxmShaderPatcherId depthId = gxm.program("world_depth_f", kDepthFragment);
    if (!vertexId || !worldId || !maskedId || !fogId || !depthId)
        return false;
    vertexGxp_ = sceGxmShaderPatcherGetProgramFromId(vertexId);

    // Vertex3D: u, v (floats), colour (four bytes), x, y, z (floats).
    const SceGxmVertexAttribute attributes[3] = {
        attribute(vertexGxp_, "aTexcoord", 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2),
        attribute(vertexGxp_, "aColor", 8, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4),
        attribute(vertexGxp_, "aPosition", 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3),
    };
    static_assert(sizeof(Vertex3D) == 24);
    SceGxmVertexStream stream{};
    stream.stride = sizeof(Vertex3D);
    stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
    if (sceGxmShaderPatcherCreateVertexProgram(gxm.patcher(), vertexId, attributes, 3, &stream, 1,
                                               &vertex_) < 0)
        return false;
    // (Kept vertices: by 32-bit indices into their pool.)
    stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_32BIT;
    if (sceGxmShaderPatcherCreateVertexProgram(gxm.patcher(), vertexId, attributes, 3, &stream, 1,
                                               &keptVertex_) < 0)
        return false;
    const char* const rowNames[4] = {"uRowX", "uRowY", "uRowZ", "uRowW"};
    for (int i = 0; i < 4; ++i)
        uniformRows_[i] = sceGxmProgramFindParameterByName(vertexGxp_, rowNames[i]);
    uniformFog_ = sceGxmProgramFindParameterByName(vertexGxp_, "uFog");
    uniformLight_ = sceGxmProgramFindParameterByName(vertexGxp_, "uLight");

    auto fragment = [&](SceGxmShaderPatcherId id, const SceGxmBlendInfo* blend,
                        SceGxmFragmentProgram** out) {
        return sceGxmShaderPatcherCreateFragmentProgram(
                   gxm.patcher(), id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                   SCE_GXM_MULTISAMPLE_NONE, blend, vertexGxp_, out) >= 0;
    };
    SceGxmBlendInfo alpha{};
    alpha.colorMask = SCE_GXM_COLOR_MASK_ALL;
    alpha.colorFunc = SCE_GXM_BLEND_FUNC_ADD;
    alpha.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
    alpha.colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
    alpha.colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    alpha.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
    alpha.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
    SceGxmBlendInfo add = alpha;
    add.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
    add.colorDst = SCE_GXM_BLEND_FACTOR_ONE;
    SceGxmBlendInfo none{};
    none.colorMask = SCE_GXM_COLOR_MASK_NONE;
    none.colorFunc = SCE_GXM_BLEND_FUNC_NONE;
    none.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
    none.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
    none.colorDst = SCE_GXM_BLEND_FACTOR_ZERO;
    none.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
    none.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
    return fragment(worldId, nullptr, &opaque_) && fragment(maskedId, nullptr, &masked_) &&
           fragment(maskedId, &alpha, &translucent_) && fragment(fogId, &add, &fogPass_) &&
           fragment(depthId, &none, &depthOnly_);
}


void VitaRenderer3D::beginScene(const platform::Camera3D& camera, int transparentIndex)
{
    Gxm& gxm = Gxm::instance();
    if (!gxm.started())
        return;
    if (!programsTried_) {
        programsTried_ = true;
        poolReady_ = pool_.init() && makePrograms();
        keptReady_ = poolReady_ && kept_.init();
    }
    if (!poolReady_)
        return;
    gxm.beginFrame();
    pool_.collect(gxm.frameNumber());
    kept_.collect(gxm.frameNumber());
    sceneOpen_ = true;
    sceneFull_ = false;
    key_ = transparentIndex & 0xff;
    remap_ = nullptr;
    skyMark_ = 0;
    light_ = -1;
    paletteCount_ = 0;
    white_ = nullptr;
    windowCount_ = 0;
    windowVertices_ = nullptr;
    windowUsed_ = 0;
    windowRoom_ = 0;
    boundsOutside_ = false;
    boundProgram_ = nullptr;
    boundVertex_ = nullptr;

    // The view window on the screen, scaled as the frame is.
    const VitaVideo::Layout l = video_.layout();
    if (l.srcWidth <= 0 || l.srcHeight <= 0) {
        sceneOpen_ = false;
        return;
    }
    viewX_ = l.x + camera.windowX * l.width / l.srcWidth;
    viewY_ = l.y + camera.windowY * l.height / l.srcHeight;
    viewW_ = camera.windowWidth * l.width / l.srcWidth;
    viewH_ = camera.windowHeight * l.height / l.srcHeight;

    // The screen black (outside the frame too: its borders), the view
    // window with it; the depth and stencil are the scene's own, cleared.
    gxm.use2D();
    gxm.clear(0xff000000u);

    // World to clip: right r = (s, -c, 0), up (0, 0, 1), forward
    // f = (c, s, 0); x = r.q * scaleX, y = q.z * scaleY, w = f.q (the view
    // depth), z from it between the near and far planes (q = p - eye).
    const float c = std::cos(camera.angle), s = std::sin(camera.angle);
    const float ex = camera.x, ey = camera.y, ez = camera.z;
    const float n = camera.nearZ, f = camera.farZ;
    const float rowW[4] = {c, s, 0, -(c * ex + s * ey)};
    const float a = (f + n) / (f - n), b = -2 * f * n / (f - n);
    const float rows[4][4] = {
        {s * camera.scaleX, -c * camera.scaleX, 0, -(s * ex - c * ey) * camera.scaleX},
        {0, 0, camera.scaleY, -ez * camera.scaleY},
        {a * rowW[0], a * rowW[1], 0, a * rowW[3] + b},
        {rowW[0], rowW[1], rowW[2], rowW[3]},
    };
    std::memcpy(rows_, rows, sizeof rows_);
    // DRAW DISTANCE: fading from fogNear to fogFar (0: none).
    const bool fogged = camera.fogFar > camera.fogNear && camera.fogFar > 0;
    fog_[0] = camera.fogNear;
    fog_[1] = fogged ? 1.0f / (camera.fogFar - camera.fogNear) : 0.0f;
    fog_[2] = fogged ? 1.0f : 0.0f;
    fog_[3] = 0;

    // The view's planes in the world (setBounds): near, right, left, top,
    // bottom.
    auto plane = [&](float x, float y, float z) {
        return Plane{x, y, z, -(x * ex + y * ey + z * ez)};
    };
    planes_[0] = plane(c, s, 0);
    planes_[0].d -= n;
    planes_[1] = plane(c - camera.scaleX * s, s + camera.scaleX * c, 0);
    planes_[2] = plane(c + camera.scaleX * s, s - camera.scaleX * c, 0);
    planes_[3] = plane(c, s, -camera.scaleY);
    planes_[4] = plane(c, s, camera.scaleY);

    use3D();
    video_.setOverlayKey(key_);
}

void VitaRenderer3D::use3D()
{
    SceGxmContext* const context = Gxm::instance().context();
    const float halfW = static_cast<float>(viewW_) / 2, halfH = static_cast<float>(viewH_) / 2;
    sceGxmSetViewport(context, static_cast<float>(viewX_) + halfW, halfW,
                      static_cast<float>(viewY_) + halfH, -halfH, 0.5f, 0.5f);
    sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, static_cast<unsigned>(viewX_),
                        static_cast<unsigned>(viewY_), static_cast<unsigned>(viewX_ + viewW_ - 1),
                        static_cast<unsigned>(viewY_ + viewH_ - 1));
    boundProgram_ = nullptr;
    boundVertex_ = nullptr;
}

void VitaRenderer3D::setShadeIndex(int index, int opacity)
{
    video_.setViewShade(index, opacity);
}

const std::uint32_t* VitaRenderer3D::paletteFor(const std::uint8_t* remap)
{
    for (int i = 0; i < paletteCount_; ++i)
        if (palettes_[i].remap == remap)
            return palettes_[i].entries;
    if (paletteCount_ == static_cast<int>(palettes_.size()))
        return palettes_[0].entries;
    auto* const entries = static_cast<std::uint32_t*>(Gxm::instance().frameAlloc(256 * 4, 64));
    if (!entries)
        return paletteCount_ ? palettes_[0].entries : nullptr;
    const std::uint32_t* const colours = video_.palette();
    for (int i = 0; i < 256; ++i)
        entries[i] = colours[remap ? remap[i] : i];
    entries[key_] &= 0x00ffffffu; // (see-through in masked textures)
    palettes_[paletteCount_++] = {remap, entries};
    return entries;
}

const std::uint32_t* VitaRenderer3D::whitePalette()
{
    if (white_)
        return white_;
    auto* const entries = static_cast<std::uint32_t*>(Gxm::instance().frameAlloc(256 * 4, 64));
    if (!entries)
        return nullptr;
    for (int i = 0; i < 256; ++i)
        entries[i] = 0xffffffffu;
    entries[key_] = 0x00ffffffu;
    white_ = entries;
    return white_;
}

Vertex3D* VitaRenderer3D::record(const TexturePool::Entry* texture, Blend3D blend, int count)
{
    if (sceneFull_)
        return nullptr;
    if (windowCount_ == kWindowDraws || windowUsed_ + count > windowRoom_)
        flushWindow();
    // (A window's vertices: after the last window's in the block, or a new
    // block where it has no room for them.)
    if (windowVertices_ && windowUsed_ + count > windowRoom_)
        windowVertices_ = nullptr;
    if (!windowVertices_) {
        windowVertices_ = static_cast<Vertex3D*>(
            Gxm::instance().frameAlloc(kWindowVertices * sizeof(Vertex3D), 16));
        windowUsed_ = 0;
        windowRoom_ = windowVertices_ ? kWindowVertices : 0;
        if (!windowVertices_) {
            sceneFull_ = true; // (the frame's part of the ring: the rest dropped)
            return nullptr;
        }
    }
    if (!addDraw(texture, blend, false, static_cast<std::uint32_t>(windowUsed_), count))
        return nullptr;
    Vertex3D* const v = windowVertices_ + windowUsed_;
    windowUsed_ += count;
    return v;
}

bool VitaRenderer3D::addDraw(const TexturePool::Entry* texture, Blend3D blend, bool kept,
                             std::uint32_t first, int count)
{
    const std::uint32_t* palette = blend == Blend3D::DepthOnly ? nullptr
                                   : blend == Blend3D::Fog     ? whitePalette()
                                                               : paletteFor(remap_);
    if (blend != Blend3D::DepthOnly && !palette)
        return false;
    window_[windowCount_++] = {texture,
                               palette,
                               static_cast<std::uint8_t>(blend),
                               blend == Blend3D::DepthOnly ? skyMark_ : std::uint8_t{0},
                               kept,
                               static_cast<std::uint16_t>(count),
                               first,
                               blend == Blend3D::Fog || blend == Blend3D::DepthOnly ? -1.0f
                                                                                    : light_};
    stats_.vertices += count;
    return true;
}

const VitaRenderer3D::TexturePool::Entry*
VitaRenderer3D::textureFor(const platform::Texture3D& texture, Blend3D blend, bool& ok)
{
    ok = blend == Blend3D::DepthOnly;
    if (ok)
        return nullptr;
    if (!texture.pixels)
        return nullptr;
    TexturePool::Entry* found = pool_.find(texture.pixels);
    if (!found)
        found = pool_.write(texture); // (not told of it: copied now)
    if (!found)
        return nullptr;
    found->used = Gxm::instance().frameNumber();
    ok = true;
    return found;
}

void VitaRenderer3D::drawPolygon(const platform::Texture3D& texture, Blend3D blend,
                                 const Vertex3D* vertices, int count)
{
    if (!sceneOpen_ || count < 3 || count > kWindowVertices)
        return;
    ++stats_.polygons;
    if (boundsOutside_) {
        ++stats_.dropped;
        return;
    }
    bool ok = false;
    const TexturePool::Entry* entry = textureFor(texture, blend, ok);
    if (!ok)
        return;
    if (Vertex3D* v = record(entry, blend, count))
        std::memcpy(v, vertices, static_cast<std::size_t>(count) * sizeof(Vertex3D));
    if (blend == Blend3D::Translucent)
        flushWindow(); // (blended in the order given)
}

Vertex3D* VitaRenderer3D::keepVertices(int count)
{
    return keptReady_ ? kept_.take(count) : nullptr;
}

void VitaRenderer3D::releaseKept(Vertex3D* kept, int count)
{
    kept_.release(kept, count, Gxm::instance().frameNumber());
}

void VitaRenderer3D::releaseAllKept()
{
    kept_.releaseAll(Gxm::instance().frameNumber());
}

void VitaRenderer3D::drawKept(const platform::Texture3D& texture, Blend3D blend,
                              const Vertex3D* kept, int count)
{
    if (!sceneOpen_ || sceneFull_ || count < 3 || count > 0xffff || !kept)
        return;
    ++stats_.polygons;
    if (boundsOutside_) {
        ++stats_.dropped;
        return;
    }
    bool ok = false;
    const TexturePool::Entry* entry = textureFor(texture, blend, ok);
    if (!ok)
        return;
    if (windowCount_ == kWindowDraws)
        flushWindow();
    addDraw(entry, blend, true, static_cast<std::uint32_t>(kept - kept_.base()), count);
    if (blend == Blend3D::Translucent)
        flushWindow(); // (blended in the order given)
}

void VitaRenderer3D::setBounds(const platform::Bounds3D* bounds)
{
    boundsOutside_ = false;
    if (!sceneOpen_ || !bounds)
        return;
    // Outside one plane by its corner nearest the inside: all of it
    // outside, its polygons dropped (the GPU would clip them all away).
    for (const Plane& p : planes_) {
        const float most = p.x * (p.x >= 0 ? bounds->maxX : bounds->minX) +
                           p.y * (p.y >= 0 ? bounds->maxY : bounds->minY) +
                           p.z * (p.z >= 0 ? bounds->maxZ : bounds->minZ) + p.d;
        if (most < 0) {
            boundsOutside_ = true;
            return;
        }
    }
}

void VitaRenderer3D::bindDraw(const Draw& draw)
{
    SceGxmContext* const context = Gxm::instance().context();
    const auto blend = static_cast<Blend3D>(draw.blend);
    SceGxmFragmentProgram* const program = blend == Blend3D::Opaque        ? opaque_
                                           : blend == Blend3D::Masked      ? masked_
                                           : blend == Blend3D::Translucent ? translucent_
                                           : blend == Blend3D::Fog         ? fogPass_
                                                                           : depthOnly_;
    SceGxmVertexProgram* const vertex = draw.kept ? keptVertex_ : vertex_;
    if (boundVertex_ != vertex || boundProgram_ != program) {
        sceGxmSetVertexProgram(context, vertex);
        boundVertex_ = vertex;
        sceGxmSetFragmentProgram(context, program);
        boundProgram_ = program;
    }
    void* uniforms = nullptr;
    sceGxmReserveVertexDefaultUniformBuffer(context, &uniforms);
    for (int i = 0; i < 4; ++i)
        sceGxmSetUniformDataF(uniforms, uniformRows_[i], 0, 4, rows_[i]);
    sceGxmSetUniformDataF(uniforms, uniformFog_, 0, 4, fog_);
    // Doom's light by the distance (setLight): its starting colormap; none
    // (the vertex colours as they are): one far below any (the shader's
    // clamp makes it full bright).
    const float light[4] = {draw.light >= 0 ? draw.light : -1.0e6f, 0.0f, 0.0f, 0.0f};
    sceGxmSetUniformDataF(uniforms, uniformLight_, 0, 4, light);

    sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    sceGxmSetFrontDepthWriteEnable(context, blend == Blend3D::Translucent || blend == Blend3D::Fog
                                                ? SCE_GXM_DEPTH_WRITE_DISABLED
                                                : SCE_GXM_DEPTH_WRITE_ENABLED);
    // The stencil: a fog pass only where nothing fogged a pixel since it
    // was drawn (counting up); else what is drawn takes its sky mark (0:
    // none, a sky's mark cleared where something covers it).
    if (blend == Blend3D::Fog) {
        sceGxmSetFrontStencilRef(context, 0);
        sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_INCR, 0xff, 0xff);
    } else {
        sceGxmSetFrontStencilRef(context, static_cast<unsigned>(draw.mark) << 4);
        sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xff, 0xff);
    }
    if (blend == Blend3D::DepthOnly || !draw.texture)
        return;
    SceGxmTexture texture;
    sceGxmTextureInitLinear(&texture, draw.texture->data, SCE_GXM_TEXTURE_FORMAT_P8_ABGR,
                            static_cast<unsigned>(draw.texture->width),
                            static_cast<unsigned>(draw.texture->height), 0);
    sceGxmTextureSetPalette(&texture, draw.palette);
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_REPEAT);
    sceGxmTextureSetVAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_REPEAT);
    sceGxmSetFragmentTexture(context, 0, &texture);
}

void VitaRenderer3D::flushWindow()
{
    if (windowCount_ == 0)
        return;
    Gxm& gxm = Gxm::instance();
    // By blend, then texture, then palette; the order recorded kept among
    // equals (std::stable_sort).
    std::array<std::uint16_t, kWindowDraws> order;
    for (int i = 0; i < windowCount_; ++i)
        order[i] = static_cast<std::uint16_t>(i);
    // (Kept or not apart: their vertices in other memory.)
    auto key = [this](int i) {
        const Draw& d = window_[i];
        return std::make_tuple(blendRank(static_cast<Blend3D>(d.blend)), d.kept,
                               reinterpret_cast<std::uintptr_t>(d.texture),
                               reinterpret_cast<std::uintptr_t>(d.palette), d.light, d.mark);
    };
    std::stable_sort(order.begin(), order.begin() + windowCount_,
                     [&key](int a, int b) { return key(a) < key(b); });

    // The window's vertices by 16-bit indices, the kept pool's by 32-bit.
    int triangles = 0;
    int keptTriangles = 0;
    for (int i = 0; i < windowCount_; ++i)
        (window_[i].kept ? keptTriangles : triangles) += window_[i].count - 2;
    auto* indices = static_cast<std::uint16_t*>(
        gxm.frameAlloc(static_cast<std::size_t>(3 * triangles) * sizeof(std::uint16_t), 16));
    auto* keptIndices = static_cast<std::uint32_t*>(
        gxm.frameAlloc(static_cast<std::size_t>(3 * keptTriangles) * sizeof(std::uint32_t), 16));
    if ((triangles && !indices) || (keptTriangles && !keptIndices)) {
        sceneFull_ = true;
        windowCount_ = 0;
        return;
    }
    // Polygons drawn alike next to each other: one triangle list, their
    // fans' triangles in order.
    int n = 0;
    int keptN = 0;
    const void* stream = nullptr;
    for (int i = 0; i < windowCount_;) {
        const Draw& d = window_[order[i]];
        int j = i;
        const int start = d.kept ? keptN : n;
        while (j < windowCount_) {
            const Draw& e = window_[order[j]];
            if (e.blend != d.blend || e.kept != d.kept || e.texture != d.texture ||
                e.palette != d.palette || e.light != d.light || e.mark != d.mark)
                break;
            for (int t = 1; t + 1 < e.count; ++t) {
                if (e.kept) {
                    keptIndices[keptN++] = e.first;
                    keptIndices[keptN++] = e.first + static_cast<std::uint32_t>(t);
                    keptIndices[keptN++] = e.first + static_cast<std::uint32_t>(t + 1);
                } else {
                    indices[n++] = static_cast<std::uint16_t>(e.first);
                    indices[n++] = static_cast<std::uint16_t>(e.first + t);
                    indices[n++] = static_cast<std::uint16_t>(e.first + t + 1);
                }
            }
            ++j;
        }
        const void* const from = d.kept ? static_cast<const void*>(kept_.base()) : windowVertices_;
        if (stream != from) {
            sceGxmSetVertexStream(gxm.context(), 0, from);
            stream = from;
        }
        bindDraw(d);
        if (d.kept)
            sceGxmDraw(gxm.context(), SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U32,
                       keptIndices + start, static_cast<unsigned>(keptN - start));
        else
            sceGxmDraw(gxm.context(), SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16,
                       indices + start, static_cast<unsigned>(n - start));
        if (j - i > 1)
            ++stats_.batches;
        i = j;
    }
    // (The next window's vertices after these, in the same block.)
    windowCount_ = 0;
    windowVertices_ += windowUsed_;
    windowRoom_ -= windowUsed_;
    windowUsed_ = 0;
    if (windowRoom_ < 64)
        windowVertices_ = nullptr; // (a new block at the next polygon)
}

void VitaRenderer3D::drawBackground(const platform::Texture3D& texture,
                                    const platform::BackgroundStop* stops, int count, float v0,
                                    float v1, bool masked, int mark)
{
    if (!sceneOpen_ || !texture.pixels || count < 2)
        return;
    flushWindow();
    TexturePool::Entry* entry = pool_.find(texture.pixels);
    if (!entry)
        entry = pool_.write(texture);
    const std::uint32_t* palette = paletteFor(remap_);
    if (!entry || !palette)
        return;
    entry->used = Gxm::instance().frameNumber();
    Gxm& gxm = Gxm::instance();
    SceGxmContext* const context = gxm.context();
    gxm.use2D();
    // (Behind everything: no depth test; mark: only where that sky's
    // surfaces still show; else what it covers loses its marks.)
    if (mark > 0) {
        sceGxmSetFrontStencilRef(context, static_cast<unsigned>(mark & 15) << 4);
        sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xff, 0xff);
    } else {
        sceGxmSetFrontStencilRef(context, 0);
        sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xff, 0xff);
    }
    SceGxmTexture sky;
    sceGxmTextureInitLinear(&sky, entry->data, SCE_GXM_TEXTURE_FORMAT_P8_ABGR,
                            static_cast<unsigned>(entry->width),
                            static_cast<unsigned>(entry->height), 0);
    sceGxmTextureSetPalette(&sky, palette);
    sceGxmTextureSetMinFilter(&sky, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&sky, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetUAddrMode(&sky, SCE_GXM_TEXTURE_ADDR_REPEAT);
    sceGxmTextureSetVAddrMode(&sky, SCE_GXM_TEXTURE_ADDR_REPEAT);
    // A strip from each stop to the next, its x a whole pixel (strips meet
    // without a gap or an overlap).
    auto pixel = [&](float x) {
        return static_cast<float>(viewX_) + std::round(x * static_cast<float>(viewW_));
    };
    for (int i = 0; i + 1 < count; ++i) {
        const float x0 = pixel(stops[i].x), x1 = pixel(stops[i + 1].x);
        if (x1 <= x0)
            continue;
        gxm.drawTexture(sky, x0, static_cast<float>(viewY_), x1 - x0, static_cast<float>(viewH_),
                        stops[i].u, v0, stops[i + 1].u, v1,
                        masked ? Gxm::Draw2D::Masked : Gxm::Draw2D::Opaque);
    }
    use3D();
}

void VitaRenderer3D::endScene()
{
    if (!sceneOpen_)
        return;
    flushWindow();
    sceneOpen_ = false;
    windowVertices_ = nullptr;
    Gxm::instance().use2D();
    sceGxmSetRegionClip(Gxm::instance().context(), SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0,
                        Gxm::kWidth - 1, Gxm::kHeight - 1);
}

void VitaRenderer3D::textureWritten(const platform::Texture3D& texture, bool /*inBlocks*/)
{
    if (!poolReady_) {
        // (Before the first scene: the pool and programs made now.)
        if (programsTried_ || !Gxm::instance().started())
            return;
        programsTried_ = true;
        poolReady_ = pool_.init() && makePrograms();
        if (!poolReady_)
            return;
    }
    pool_.write(texture);
}

platform::Renderer3D::Stats VitaRenderer3D::takeStats()
{
    Stats stats = stats_;
    stats.vramHeldBytes = static_cast<std::uint32_t>(pool_.heldBytes());
    stats_ = {};
    return stats;
}

} // namespace vita
