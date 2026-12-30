// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaRenderer3D.h"

#include "Gxm.h"
#include "VitaVideo.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vita {

namespace {

using platform::Blend3D;
using platform::Vertex3D;

// The textures' pool (GPU memory, for good): a big level's walls, floors
// and sprites, with room to spare.
constexpr std::size_t kPoolBytes = 48u * 1024 * 1024;
constexpr std::size_t kPoolAlign = 64;

// The 3D view's shaders. The vertex: GpuVertex (Vertex3D's u, v, colour,
// position, and the polygon's light); the camera's matrix as four rows;
// DRAW DISTANCE's fog as a factor, 1 near, 0 (black) at the far end.
constexpr char kWorldVertex[] = R"(
void main(float2 aTexcoord, float4 aColor, float3 aPosition, float aLight,
          uniform float4 uRowX, uniform float4 uRowY, uniform float4 uRowZ, uniform float4 uRowW,
          uniform float4 uFog,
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
	oLight = float2(aLight, oPosition.w);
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
// A fog pass: the vertex colour where the texture is (added), as much as
// the light leaves the pixel dark (setLight; none, full bright: no fog).
constexpr char kFogFragment[] = R"(
float4 main(float2 vTexcoord : TEXCOORD0, float4 vColor : COLOR, float vFog : TEXCOORD1,
            float2 vLight : TEXCOORD2, uniform sampler2D uTexture) : COLOR
{
	float4 t = tex2D(uTexture, vTexcoord);
	if (t.a < 0.5)
		discard;
	float level = clamp(vLight.x - 1280.0 / max(vLight.y, 1.0), 0.0, 31.0);
	return float4(vColor.rgb * (level * (1.0 / 32.0) * vFog), 1.0);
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
        ++changes_;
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
        ++changes_;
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

    // GpuVertex: u, v (floats), colour (four bytes), x, y, z, light (floats).
    const SceGxmVertexAttribute attributes[4] = {
        attribute(vertexGxp_, "aTexcoord", 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2),
        attribute(vertexGxp_, "aColor", 8, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4),
        attribute(vertexGxp_, "aPosition", 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3),
        attribute(vertexGxp_, "aLight", 24, SCE_GXM_ATTRIBUTE_FORMAT_F32, 1),
    };
    static_assert(sizeof(Vertex3D) == 24 && sizeof(GpuVertex) == 28 &&
                  offsetof(GpuVertex, light) == 24);
    SceGxmVertexStream stream{};
    stream.stride = sizeof(GpuVertex);
    stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
    if (sceGxmShaderPatcherCreateVertexProgram(gxm.patcher(), vertexId, attributes, 4, &stream, 1,
                                               &vertex_) < 0)
        return false;
    const char* const rowNames[4] = {"uRowX", "uRowY", "uRowZ", "uRowW"};
    for (int i = 0; i < 4; ++i)
        uniformRows_[i] = sceGxmProgramFindParameterByName(vertexGxp_, rowNames[i]);
    uniformFog_ = sceGxmProgramFindParameterByName(vertexGxp_, "uFog");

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
    }
    if (!poolReady_)
        return;
    // (At the first scene: the pool may have been made by textureWritten.)
    if (!renderTried_) {
        renderTried_ = true;
        startRenderThread();
    }
    gxm.beginFrame();
    pool_.collect(gxm.frameNumber());
    sceneOpen_ = true;
    sceneFull_ = false;
    key_ = transparentIndex & 0xff;
    remap_ = nullptr;
    skyMark_ = 0;
    light_ = -1;
    paletteCount_ = 0;
    lastRemap_ = nullptr;
    lastPalette_ = nullptr;
    white_ = nullptr;
    windowCount_ = 0;
    windowTriangles_ = 0;
    windowVertices_ = nullptr;
    windowUsed_ = 0;
    windowRoom_ = 0;
    boundsOutside_ = false;
    boundProgram_ = nullptr;
    bound_.valid = false;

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
    bound_.valid = false;
}

void VitaRenderer3D::setShadeIndex(int index, int opacity)
{
    video_.setViewShade(index, opacity);
}

const std::uint32_t* VitaRenderer3D::paletteFor(const std::uint8_t* remap)
{
    if (lastPalette_ && remap == lastRemap_)
        return lastPalette_;
    const std::uint32_t* const entries = findPalette(remap);
    lastRemap_ = remap;
    lastPalette_ = entries;
    return entries;
}

const std::uint32_t* VitaRenderer3D::findPalette(const std::uint8_t* remap)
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

VitaRenderer3D::GpuVertex* VitaRenderer3D::record(const TexturePool::Entry* texture, Blend3D blend,
                                                  int count)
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
        windowVertices_ = static_cast<GpuVertex*>(
            Gxm::instance().frameAlloc(kWindowVertices * sizeof(GpuVertex), 16));
        windowUsed_ = 0;
        windowRoom_ = windowVertices_ ? kWindowVertices : 0;
        if (!windowVertices_) {
            sceneFull_ = true; // (the frame's part of the ring: the rest dropped)
            return nullptr;
        }
    }
    const std::uint32_t* palette = blend == Blend3D::DepthOnly ? nullptr
                                   : blend == Blend3D::Fog     ? whitePalette()
                                                               : paletteFor(remap_);
    if (blend != Blend3D::DepthOnly && !palette)
        return nullptr;
    window_[windowCount_++] = {texture,
                               palette,
                               static_cast<std::uint8_t>(blend),
                               blend == Blend3D::DepthOnly ? skyMark_ : std::uint8_t{0},
                               static_cast<std::uint16_t>(windowUsed_),
                               static_cast<std::uint16_t>(count)};
    GpuVertex* const v = windowVertices_ + windowUsed_;
    windowUsed_ += count;
    windowTriangles_ += count - 2;
    stats_.vertices += count;
    return v;
}

void VitaRenderer3D::drawPolygon(const platform::Texture3D& texture, Blend3D blend,
                                 const Vertex3D* vertices, int count)
{
    const platform::PhaseScope phase(platform::Phase::Emit);
    if (!sceneOpen_ || count < 3 || count > kWindowVertices)
        return;
    ++stats_.polygons;
    if (boundsOutside_) {
        ++stats_.dropped;
        return;
    }
    const TexturePool::Entry* entry = nullptr;
    if (blend != Blend3D::DepthOnly) {
        if (!texture.pixels)
            return;
        // (The polygons before's as a rule: walls and floors come in runs.)
        TexturePool::Entry* found = texture.pixels == lastPixels_ && pool_.changes() == lastChanges_
                                        ? lastEntry_
                                        : pool_.find(texture.pixels);
        if (!found)
            found = pool_.write(texture); // (not told of it: copied now)
        if (!found)
            return;
        found->used = Gxm::instance().frameNumber();
        lastPixels_ = texture.pixels;
        lastEntry_ = found;
        lastChanges_ = pool_.changes();
        entry = found;
    }
    if (GpuVertex* v = record(entry, blend, count)) {
        // Each vertex with the polygon's light (setLight; none, a depth-only
        // surface: one far below any, the shader's clamp full bright), so
        // that polygons in different light still go in one batch.
        const float light = blend != Blend3D::DepthOnly && light_ >= 0 ? light_ : -1.0e6f;
        for (int i = 0; i < count; ++i) {
            std::memcpy(&v[i], &vertices[i], sizeof(Vertex3D));
            v[i].light = light;
        }
    }
}

void VitaRenderer3D::setBounds(const platform::Bounds3D* bounds)
{
    const platform::PhaseScope phase(platform::Phase::Test);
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
    if (boundProgram_ != program) {
        sceGxmSetVertexProgram(context, vertex_);
        sceGxmSetFragmentProgram(context, program);
        boundProgram_ = program;
    }
    void* uniforms = nullptr;
    sceGxmReserveVertexDefaultUniformBuffer(context, &uniforms);
    for (int i = 0; i < 4; ++i)
        sceGxmSetUniformDataF(uniforms, uniformRows_[i], 0, 4, rows_[i]);
    sceGxmSetUniformDataF(uniforms, uniformFog_, 0, 4, fog_);

    // (The state below set only when it changes: draws in a row mostly
    // differ in their texture or light alone.)
    if (!bound_.valid) {
        sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
        bound_.valid = true;
        bound_.depthWrite = -1;
        bound_.stencil = -1;
        bound_.texture = nullptr;
        bound_.palette = nullptr;
    }
    const int depthWrite = blend == Blend3D::Translucent || blend == Blend3D::Fog ? 0 : 1;
    if (bound_.depthWrite != depthWrite) {
        sceGxmSetFrontDepthWriteEnable(context, depthWrite ? SCE_GXM_DEPTH_WRITE_ENABLED
                                                           : SCE_GXM_DEPTH_WRITE_DISABLED);
        bound_.depthWrite = depthWrite;
    }
    // The stencil: a fog pass only where nothing fogged a pixel since it
    // was drawn (counting up); else what is drawn takes its sky mark (0:
    // none, a sky's mark cleared where something covers it).
    const int stencil = blend == Blend3D::Fog ? 16 : draw.mark;
    if (bound_.stencil != stencil) {
        if (blend == Blend3D::Fog) {
            sceGxmSetFrontStencilRef(context, 0);
            sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                                      SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_INCR, 0xff, 0xff);
        } else {
            sceGxmSetFrontStencilRef(context, static_cast<unsigned>(draw.mark) << 4);
            sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                                      SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xff,
                                      0xff);
        }
        bound_.stencil = stencil;
    }
    if (blend == Blend3D::DepthOnly || !draw.texture)
        return;
    if (bound_.texture == draw.texture && bound_.palette == draw.palette)
        return;
    bound_.texture = draw.texture;
    bound_.palette = draw.palette;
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

// A full window to the GPU: handed to the render thread (core 1) with
// room for its indices, while the next is filled here; or drawn here when
// there is no thread.
void VitaRenderer3D::flushWindow()
{
    if (windowCount_ == 0)
        return;
    const platform::PhaseScope phase(platform::Phase::Send);
    Window& w = windows_[filling_];
    w.count = windowCount_;
    w.vertices = windowVertices_;
    w.indices = static_cast<std::uint16_t*>(Gxm::instance().frameAlloc(
        static_cast<std::size_t>(3 * windowTriangles_) * sizeof(std::uint16_t), 16));
    if (!w.indices) {
        sceneFull_ = true; // (the frame's part of the ring: the rest dropped)
        windowCount_ = 0;
        windowTriangles_ = 0;
        return;
    }
    if (renderThread_ >= 0) {
        w.number = ++handed_;
        std::atomic_thread_fence(std::memory_order_release);
        sceKernelSignalSema(readySema_, 1);
        filling_ ^= 1;
        waitFor(windows_[filling_].number); // (its last turn drawn)
        window_ = windows_[filling_].draws.data();
    } else {
        drawWindow(w);
    }
    // (The next window's vertices after these, in the same block.)
    windowCount_ = 0;
    windowTriangles_ = 0;
    windowVertices_ += windowUsed_;
    windowRoom_ -= windowUsed_;
    windowUsed_ = 0;
    if (windowRoom_ < 64)
        windowVertices_ = nullptr; // (a new block at the next polygon)
}

void VitaRenderer3D::waitFor(unsigned number)
{
    while (done_.load(std::memory_order_acquire) < number)
        sceKernelWaitSema(doneSema_, 1, nullptr);
}

void VitaRenderer3D::drain()
{
    flushWindow();
    if (renderThread_ >= 0)
        waitFor(handed_);
}

int VitaRenderer3D::renderEntry(SceSize /*args*/, void* argp)
{
    VitaRenderer3D& self = **static_cast<VitaRenderer3D**>(argp);
    int next = 0;
    for (;;) {
        sceKernelWaitSema(self.readySema_, 1, nullptr);
        std::atomic_thread_fence(std::memory_order_acquire);
        self.drawWindow(self.windows_[next]);
        next ^= 1;
        self.done_.fetch_add(1, std::memory_order_release);
        sceKernelSignalSema(self.doneSema_, 1);
    }
}

void VitaRenderer3D::startRenderThread()
{
    char line[160];
    readySema_ = sceKernelCreateSema("doom_render_ready", 0, 0, 2, nullptr);
    doneSema_ = sceKernelCreateSema("doom_render_done", 0, 0, 1 << 30, nullptr);
    SceUID thread = -1;
    int started = -1;
    if (readySema_ >= 0 && doneSema_ >= 0) {
        thread = sceKernelCreateThread("doom_render", renderEntry, 0x10000100, 64 * 1024, 0,
                                       SCE_KERNEL_CPU_MASK_USER_1, nullptr);
        VitaRenderer3D* self = this;
        if (thread >= 0)
            started = sceKernelStartThread(thread, sizeof self, &self);
    }
    if (started >= 0) {
        renderThread_ = thread;
        Gxm::instance().log("gxm: the 3D view's windows drawn by a thread on core 1\n");
        return;
    }
    std::snprintf(line, sizeof line,
                  "gxm: no render thread (semaphores %08x %08x, thread %08x, start %08x): the "
                  "3D view's windows drawn here\n",
                  static_cast<unsigned>(readySema_), static_cast<unsigned>(doneSema_),
                  static_cast<unsigned>(thread), static_cast<unsigned>(started));
    Gxm::instance().log(line);
}

// A window's draws sorted, their indices made and drawn (the render
// thread's, or flushWindow's with none).
void VitaRenderer3D::drawWindow(Window& w)
{
    Gxm& gxm = Gxm::instance();
    const Draw* const draws = w.draws.data();
    const int drawCount = w.count;
    // By blend, then texture, then palette and mark; the order
    // recorded kept among equals (its place the last of the key). Each
    // draw's key made once, compared as plain numbers.
    struct Key
    {
        std::uint64_t blendTexture; // blend rank, texture
        std::uint64_t paletteMark;  // palette, mark, place in the window
        bool operator<(const Key& o) const
        {
            return blendTexture != o.blendTexture ? blendTexture < o.blendTexture
                                                  : paletteMark < o.paletteMark;
        }
    };
    static std::array<Key, kWindowDraws> keys;
    for (int i = 0; i < drawCount; ++i) {
        const Draw& d = draws[i];
        const auto blend = static_cast<Blend3D>(d.blend);
        const auto rank = static_cast<std::uint64_t>(blendRank(blend)) << 32;
        // (Translucent ones blended in the order given: by their place
        // alone, last; next to each other they still share a batch.)
        if (blend == Blend3D::Translucent) {
            keys[i] = {rank, static_cast<std::uint32_t>(i)};
            continue;
        }
        keys[i] = {rank | static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(d.texture)),
                   static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(d.palette)) << 32 |
                       static_cast<std::uint32_t>(d.mark) << 16 | static_cast<std::uint32_t>(i)};
    }
    std::sort(keys.begin(), keys.begin() + drawCount);
    std::array<std::uint16_t, kWindowDraws> order;
    for (int i = 0; i < drawCount; ++i)
        order[i] = static_cast<std::uint16_t>(keys[i].paletteMark & 0xffff);

    std::uint16_t* const indices = w.indices;
    sceGxmSetVertexStream(gxm.context(), 0, w.vertices);
    static_assert(kWindowVertices <= 0xffff); // (16-bit indices)
    // Polygons drawn alike next to each other: one triangle list, their
    // fans' triangles in order.
    int n = 0;
    for (int i = 0; i < drawCount;) {
        const Draw& d = draws[order[i]];
        int j = i;
        const int start = n;
        while (j < drawCount) {
            const Draw& e = draws[order[j]];
            if (e.blend != d.blend || e.texture != d.texture || e.palette != d.palette ||
                e.mark != d.mark)
                break;
            for (int t = 1; t + 1 < e.count; ++t) {
                indices[n++] = e.first;
                indices[n++] = static_cast<std::uint16_t>(e.first + t);
                indices[n++] = static_cast<std::uint16_t>(e.first + t + 1);
            }
            ++j;
        }
        bindDraw(d);
        sceGxmDraw(gxm.context(), SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16,
                   indices + start, static_cast<unsigned>(n - start));
        if (j - i > 1)
            ++batchesDrawn_;
        i = j;
    }
}

void VitaRenderer3D::drawBackground(const platform::Texture3D& texture,
                                    const platform::BackgroundStop* stops, int count, float v0,
                                    float v1, bool masked, int mark)
{
    if (!sceneOpen_ || !texture.pixels || count < 2)
        return;
    drain(); // (the GPU's context used here)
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
    drain();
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
    if (sceneOpen_)
        drain(); // (a copy the windows handed on may use is let go)
    pool_.write(texture);
}

platform::Renderer3D::Stats VitaRenderer3D::takeStats()
{
    Stats stats = stats_;
    stats.batches += batchesDrawn_; // (the render thread's: idle since endScene)
    batchesDrawn_ = 0;
    stats.vramHeldBytes = static_cast<std::uint32_t>(pool_.heldBytes());
    stats_ = {};
    return stats;
}

} // namespace vita
