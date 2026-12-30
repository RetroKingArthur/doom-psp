// SPDX-License-Identifier: GPL-2.0-or-later
#include "Gxm.h"

#include <libvcg.h>
#include <psp2/common_dialog.h>
#include <psp2/display.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <string>

namespace vita {

namespace {

// Main memory the GPU reads, not through the CPU's cache (written once, in
// order: write-combined).
constexpr SceKernelMemBlockType kMainUncached = SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_NC_RW;
constexpr SceKernelMemBlockType kVideoMemory = SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW;

// A frame's part of the ring: its vertices (a 3D scene's: tens of thousands
// of polygons on a big map), its frame's texture and a view layer (960x544),
// palettes, a picture behind (512x512 in full colour).
constexpr std::size_t kPartBytes = 12u * 1024 * 1024;
// Video memory kept, for textures (the hardware view's, later).
constexpr std::size_t kVideoPoolBytes = 16u * 1024 * 1024;
// The shader patcher's own memory.
constexpr std::size_t kPatcherBufferBytes = 64 * 1024;
constexpr std::size_t kPatcherUsseBytes = 64 * 1024;

std::size_t alignUp(std::size_t value, std::size_t align)
{
    return (value + align - 1) & ~(align - 1);
}

// A block of memory mapped for the GPU (its size rounded up as the kind of
// memory wants). nullptr if there is none.
void* gpuAlloc(SceKernelMemBlockType type, std::size_t bytes, SceGxmMemoryAttribFlags attributes)
{
    bytes = alignUp(bytes, type == kVideoMemory ? 256 * 1024 : 4 * 1024);
    const SceUID block = sceKernelAllocMemBlock("doom_gpu", type, bytes, nullptr);
    if (block < 0)
        return nullptr;
    void* base = nullptr;
    sceKernelGetMemBlockBase(block, &base);
    if (sceGxmMapMemory(base, bytes, attributes) < 0) {
        sceKernelFreeMemBlock(block);
        return nullptr;
    }
    return base;
}

// Memory for shader code (USSE), vertex or fragment.
void* usseAlloc(std::size_t bytes, bool fragment, unsigned* offset)
{
    bytes = alignUp(bytes, 4 * 1024);
    const SceUID block = sceKernelAllocMemBlock("doom_usse", kMainUncached, bytes, nullptr);
    if (block < 0)
        return nullptr;
    void* base = nullptr;
    sceKernelGetMemBlockBase(block, &base);
    const int mapped = fragment ? sceGxmMapFragmentUsseMemory(base, bytes, offset)
                                : sceGxmMapVertexUsseMemory(base, bytes, offset);
    if (mapped < 0) {
        sceKernelFreeMemBlock(block);
        return nullptr;
    }
    return base;
}

// What the display is given with each screen queued.
struct DisplayData
{
    void* address;
    int vsync;
};

void displayCallback(const void* callbackData)
{
    const auto* data = static_cast<const DisplayData*>(callbackData);
    SceDisplayFrameBuf frame{};
    frame.size = sizeof frame;
    frame.base = data->address;
    frame.pitch = Gxm::kStride;
    frame.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    frame.width = Gxm::kWidth;
    frame.height = Gxm::kHeight;
    sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
    if (data->vsync)
        sceDisplayWaitVblankStart();
}

// The shader patcher's host memory.
void* patcherHostAlloc(void*, SceSize size)
{
    return std::malloc(size);
}
void patcherHostFree(void*, void* memory)
{
    std::free(memory);
}

// FNV-1a: a shader's source, in its file's name (a changed shader is
// compiled again).
std::uint32_t sourceHash(const char* text)
{
    std::uint32_t hash = 2166136261u;
    for (const char* c = text; *c; ++c)
        hash = (hash ^ static_cast<unsigned char>(*c)) * 16777619u;
    return hash;
}

// The 2D's shaders. Positions in the screen's pixels, (0, 0) its top left.
constexpr char kColorVertex[] = R"(
void main(float2 aPosition, out float4 oPosition : POSITION)
{
	oPosition = float4(aPosition.x * (2.0 / 960.0) - 1.0, 1.0 - aPosition.y * (2.0 / 544.0), 0.5, 1.0);
}
)";
constexpr char kColorFragment[] = R"(
float4 main(uniform float4 uColor) : COLOR
{
	return uColor;
}
)";
constexpr char kTextureVertex[] = R"(
void main(float2 aPosition, float2 aTexcoord,
          out float4 oPosition : POSITION,
          out float2 oTexcoord : TEXCOORD0)
{
	oPosition = float4(aPosition.x * (2.0 / 960.0) - 1.0, 1.0 - aPosition.y * (2.0 / 544.0), 0.5, 1.0);
	oTexcoord = aTexcoord;
}
)";
constexpr char kTextureFragment[] = R"(
float4 main(float2 vTexcoord : TEXCOORD0, uniform sampler2D uTexture) : COLOR
{
	return tex2D(uTexture, vTexcoord);
}
)";
constexpr char kTextureMaskedFragment[] = R"(
float4 main(float2 vTexcoord : TEXCOORD0, uniform sampler2D uTexture) : COLOR
{
	float4 c = tex2D(uTexture, vTexcoord);
	if (c.a < 0.5)
		discard;
	return c;
}
)";

struct TexturedVertex
{
    float x, y, u, v;
};

} // namespace

Gxm& Gxm::instance()
{
    static Gxm gxm;
    return gxm;
}

void Gxm::log(const char* message) const
{
    if (log_)
        log_(message);
    else
        sceClibPrintf("%s", message);
}

void Gxm::fail(const std::string& message)
{
    if (error_.empty())
        error_ = message;
    log(("gxm: " + message + "\n").c_str());
}

void Gxm::init()
{
    if (context_)
        return;

    SceGxmInitializeParams init{};
    init.displayQueueMaxPendingCount = kBuffers - 1;
    init.displayQueueCallback = displayCallback;
    init.displayQueueCallbackDataSize = sizeof(DisplayData);
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    if (sceGxmInitialize(&init) < 0) {
        fail("the GPU could not start");
        return;
    }

    // The context and its rings.
    SceGxmContextParams params{};
    params.hostMem = std::malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
    params.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    params.vdmRingBufferMem =
        gpuAlloc(kMainUncached, SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
    params.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    params.vertexRingBufferMem = gpuAlloc(kMainUncached, SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE,
                                          SCE_GXM_MEMORY_ATTRIB_READ);
    params.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
    params.fragmentRingBufferMem = gpuAlloc(
        kMainUncached, SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
    params.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
    unsigned fragmentUsseOffset = 0;
    params.fragmentUsseRingBufferMem =
        usseAlloc(SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, true, &fragmentUsseOffset);
    params.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
    params.fragmentUsseRingBufferOffset = fragmentUsseOffset;
    if (!params.hostMem || !params.vdmRingBufferMem || !params.vertexRingBufferMem ||
        !params.fragmentRingBufferMem || !params.fragmentUsseRingBufferMem ||
        sceGxmCreateContext(&params, &context_) < 0) {
        fail("no GPU context (out of memory?)");
        context_ = nullptr;
        return;
    }

    SceGxmRenderTargetParams target{};
    target.width = kWidth;
    target.height = kHeight;
    target.scenesPerFrame = 1;
    target.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    target.driverMemBlock = -1;
    sceGxmCreateRenderTarget(&target, &renderTarget_);

    // The screens, in video memory, black to start with.
    for (int i = 0; i < kBuffers; ++i) {
        const std::size_t bytes = 4u * kStride * kHeight;
        surfaceData_[i] = gpuAlloc(kVideoMemory, bytes, SCE_GXM_MEMORY_ATTRIB_RW);
        std::memset(surfaceData_[i], 0, bytes);
        sceGxmColorSurfaceInit(&surfaces_[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                               SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                               SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, kWidth, kHeight, kStride,
                               surfaceData_[i]);
        sceGxmSyncObjectCreate(&syncs_[i]);
    }

    // Depth and stencil (the 3D view's; the system's dialogs want one).
    const unsigned depthWidth = alignUp(kWidth, SCE_GXM_TILE_SIZEX);
    const unsigned depthHeight = alignUp(kHeight, SCE_GXM_TILE_SIZEY);
    depthData_ = gpuAlloc(kMainUncached, 4u * depthWidth * depthHeight, SCE_GXM_MEMORY_ATTRIB_RW);
    sceGxmDepthStencilSurfaceInit(&depth_, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                  SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, depthWidth, depthData_,
                                  nullptr);

    // The shader patcher.
    SceGxmShaderPatcherParams patcher{};
    patcher.hostAllocCallback = patcherHostAlloc;
    patcher.hostFreeCallback = patcherHostFree;
    patcher.bufferMem = gpuAlloc(kMainUncached, kPatcherBufferBytes, SCE_GXM_MEMORY_ATTRIB_READ);
    patcher.bufferMemSize = kPatcherBufferBytes;
    unsigned vertexOffset = 0, fragmentOffset = 0;
    patcher.vertexUsseMem = usseAlloc(kPatcherUsseBytes, false, &vertexOffset);
    patcher.vertexUsseMemSize = kPatcherUsseBytes;
    patcher.vertexUsseOffset = vertexOffset;
    patcher.fragmentUsseMem = usseAlloc(kPatcherUsseBytes, true, &fragmentOffset);
    patcher.fragmentUsseMemSize = kPatcherUsseBytes;
    patcher.fragmentUsseOffset = fragmentOffset;
    sceGxmShaderPatcherCreate(&patcher, &patcher_);

    // The ring, and a notification for each of its parts.
    partBytes_ = kPartBytes;
    ring_ = static_cast<std::uint8_t*>(
        gpuAlloc(kMainUncached, kFrames * partBytes_, SCE_GXM_MEMORY_ATTRIB_READ));
    volatile unsigned* const region = sceGxmGetNotificationRegion();
    for (int i = 0; i < kFrames; ++i) {
        done_[i].address = region + i;
        done_[i].value = 0;
        *done_[i].address = 0;
    }

    video_ = static_cast<std::uint8_t*>(
        gpuAlloc(kVideoMemory, kVideoPoolBytes, SCE_GXM_MEMORY_ATTRIB_READ));
    videoBytes_ = video_ ? kVideoPoolBytes : 0;

    quadIndices_ = static_cast<std::uint16_t*>(videoAlloc(4 * sizeof(std::uint16_t), 16));
    for (int i = 0; i < 4; ++i)
        quadIndices_[i] = static_cast<std::uint16_t>(i);

    createPrograms();

    // The first screen shown (black), the next drawn.
    front_ = 0;
    back_ = 1;
    const DisplayData shown{surfaceData_[front_], 0};
    sceGxmDisplayQueueAddEntry(syncs_[kBuffers - 1], syncs_[front_], &shown);
}

SceGxmShaderPatcherId Gxm::program(const char* name, const char* source)
{
    // The compiled shader: from the card if this source's is there, else
    // compiled and kept there.
    char path[256] = {};
    const bool cached = shaderFolder_[0] != '\0';
    if (cached)
        std::snprintf(path, sizeof path, "%s%s-%08x.gxp", shaderFolder_, name,
                      static_cast<unsigned>(sourceHash(source)));
    void* gxp = nullptr;
    if (cached) {
        if (std::FILE* f = std::fopen(path, "rb")) {
            std::fseek(f, 0, SEEK_END);
            const long size = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (size > 0) {
                gxp = memalign(16, static_cast<std::size_t>(size));
                if (gxp && std::fread(gxp, 1, static_cast<std::size_t>(size), f) !=
                               static_cast<std::size_t>(size)) {
                    std::free(gxp);
                    gxp = nullptr;
                }
            }
            std::fclose(f);
            if (gxp && sceGxmProgramCheck(static_cast<const SceGxmProgram*>(gxp)) < 0) {
                std::free(gxp);
                gxp = nullptr;
            }
        }
    }
    if (!gxp) {
        vcgOptions options{};
        options.name = name;
        char messages[512] = {};
        void* compiled = nullptr;
        std::size_t size = 0;
        const std::uint64_t start = sceKernelGetProcessTimeWide();
        if (vcgCompile(source, &options, &compiled, &size, messages, sizeof messages) < 0) {
            fail(std::string("shader ") + name + " not compiled: " + messages);
            return nullptr;
        }
        // (Kept as long as the program: the patcher reads it.)
        gxp = memalign(16, size);
        std::memcpy(gxp, compiled, size);
        vcgFree(compiled);
        log(("gxm: shader " + std::string(name) + " compiled in " +
             std::to_string((sceKernelGetProcessTimeWide() - start) / 1000) + " ms\n")
                .c_str());
        if (cached) {
            std::string folder = shaderFolder_;
            folder.pop_back();
            ::mkdir(folder.c_str(), 0777);
            if (std::FILE* f = std::fopen(path, "wb")) {
                std::fwrite(gxp, 1, size, f);
                std::fclose(f);
            }
        }
    }
    SceGxmShaderPatcherId id = nullptr;
    if (sceGxmShaderPatcherRegisterProgram(patcher_, static_cast<const SceGxmProgram*>(gxp), &id) <
        0) {
        fail(std::string("shader ") + name + " not taken by the patcher");
        std::free(gxp);
        return nullptr;
    }
    return id;
}

void Gxm::createPrograms()
{
    const SceGxmShaderPatcherId colorV = program("color_v", kColorVertex);
    const SceGxmShaderPatcherId colorF = program("color_f", kColorFragment);
    const SceGxmShaderPatcherId textureV = program("texture_v", kTextureVertex);
    const SceGxmShaderPatcherId textureF = program("texture_f", kTextureFragment);
    const SceGxmShaderPatcherId maskedF = program("texture_masked_f", kTextureMaskedFragment);
    if (!colorV || !colorF || !textureV || !textureF || !maskedF)
        return;

    const SceGxmProgram* const colorVp = sceGxmShaderPatcherGetProgramFromId(colorV);
    const SceGxmProgram* const colorFp = sceGxmShaderPatcherGetProgramFromId(colorF);
    const SceGxmProgram* const textureVp = sceGxmShaderPatcherGetProgramFromId(textureV);

    // A rectangle's corners: x, y (pixels).
    {
        SceGxmVertexAttribute position{};
        position.streamIndex = 0;
        position.offset = 0;
        position.format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
        position.componentCount = 2;
        position.regIndex = static_cast<std::uint16_t>(sceGxmProgramParameterGetResourceIndex(
            sceGxmProgramFindParameterByName(colorVp, "aPosition")));
        SceGxmVertexStream stream{};
        stream.stride = 2 * sizeof(float);
        stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
        sceGxmShaderPatcherCreateVertexProgram(patcher_, colorV, &position, 1, &stream, 1,
                                               &colorVertex_);
        sceGxmShaderPatcherCreateFragmentProgram(
            patcher_, colorF, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
            nullptr, colorVp, &colorFragment_);
        colorParam_ = sceGxmProgramFindParameterByName(colorFp, "uColor");
    }
    // A texture's: x, y, u, v.
    {
        SceGxmVertexAttribute attributes[2] = {};
        attributes[0].streamIndex = 0;
        attributes[0].offset = 0;
        attributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
        attributes[0].componentCount = 2;
        attributes[0].regIndex = static_cast<std::uint16_t>(sceGxmProgramParameterGetResourceIndex(
            sceGxmProgramFindParameterByName(textureVp, "aPosition")));
        attributes[1].streamIndex = 0;
        attributes[1].offset = 2 * sizeof(float);
        attributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
        attributes[1].componentCount = 2;
        attributes[1].regIndex = static_cast<std::uint16_t>(sceGxmProgramParameterGetResourceIndex(
            sceGxmProgramFindParameterByName(textureVp, "aTexcoord")));
        SceGxmVertexStream stream{};
        stream.stride = sizeof(TexturedVertex);
        stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
        sceGxmShaderPatcherCreateVertexProgram(patcher_, textureV, attributes, 2, &stream, 1,
                                               &textureVertex_);
        sceGxmShaderPatcherCreateFragmentProgram(
            patcher_, textureF, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
            nullptr, textureVp, &textureOpaque_);
        SceGxmBlendInfo blend{};
        blend.colorMask = SCE_GXM_COLOR_MASK_ALL;
        blend.colorFunc = SCE_GXM_BLEND_FUNC_ADD;
        blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        blend.colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
        blend.colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
        blend.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
        sceGxmShaderPatcherCreateFragmentProgram(
            patcher_, textureF, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
            &blend, textureVp, &textureBlended_);
        sceGxmShaderPatcherCreateFragmentProgram(
            patcher_, maskedF, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
            nullptr, textureVp, &textureMasked_);
    }
}

void* Gxm::frameAlloc(std::size_t bytes, std::size_t align)
{
    const std::size_t at = alignUp(partUsed_, align);
    if (!ring_ || at + bytes > partBytes_)
        return nullptr;
    partUsed_ = at + bytes;
    return ring_ + static_cast<std::size_t>(part_) * partBytes_ + at;
}

void* Gxm::mapBlock(std::size_t bytes)
{
    if (void* block = gpuAlloc(kVideoMemory, bytes, SCE_GXM_MEMORY_ATTRIB_READ))
        return block;
    return gpuAlloc(kMainUncached, bytes, SCE_GXM_MEMORY_ATTRIB_READ);
}

void* Gxm::videoAlloc(std::size_t bytes, std::size_t align)
{
    const std::size_t at = alignUp(videoUsed_, align);
    if (!video_ || at + bytes > videoBytes_)
        return nullptr;
    videoUsed_ = at + bytes;
    return video_ + at;
}

void Gxm::beginFrame()
{
    if (!context_ || inFrame_)
        return;
    // This frame's part of the ring, once the GPU is done with what was in
    // it (kFrames frames ago: normally long since).
    part_ = static_cast<int>(frameNumber_ % kFrames);
    waitMicros_ = 0;
    if (partPending_[part_]) {
        const std::uint64_t start = sceKernelGetProcessTimeWide();
        sceGxmNotificationWait(&done_[part_]);
        waitMicros_ = static_cast<std::uint32_t>(sceKernelGetProcessTimeWide() - start);
        partPending_[part_] = false;
    }
    partUsed_ = 0;
    sceGxmBeginScene(context_, 0, renderTarget_, nullptr, nullptr, syncs_[back_], &surfaces_[back_],
                     &depth_);
    sceGxmSetCullMode(context_, SCE_GXM_CULL_NONE);
    inFrame_ = true;
    use2D();
}

void Gxm::use2D()
{
    if (!inFrame_)
        return;
    sceGxmSetViewport(context_, kWidth / 2.0f, kWidth / 2.0f, kHeight / 2.0f, -kHeight / 2.0f, 0.5f,
                      0.5f);
    sceGxmSetFrontDepthFunc(context_, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(context_, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontStencilFunc(context_, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xff, 0xff);
}

void Gxm::endFrame(bool vsync, bool dialog)
{
    if (!inFrame_)
        return;
    // The GPU says when it is done with this part of the ring.
    done_[part_].value = frameNumber_ + 1;
    sceGxmEndScene(context_, nullptr, &done_[part_]);
    partPending_[part_] = true;
    if (dialog) {
        SceCommonDialogUpdateParam update{};
        update.renderTarget.colorFormat = SCE_GXM_COLOR_FORMAT_A8B8G8R8;
        update.renderTarget.surfaceType = SCE_GXM_COLOR_SURFACE_LINEAR;
        update.renderTarget.width = kWidth;
        update.renderTarget.height = kHeight;
        update.renderTarget.strideInPixels = kStride;
        update.renderTarget.colorSurfaceData = surfaceData_[back_];
        update.renderTarget.depthSurfaceData = depthData_;
        update.displaySyncObject = syncs_[back_];
        sceCommonDialogUpdate(&update);
    }
    sceGxmPadHeartbeat(&surfaces_[back_], syncs_[back_]);
    const DisplayData shown{surfaceData_[back_], vsync ? 1 : 0};
    sceGxmDisplayQueueAddEntry(syncs_[front_], syncs_[back_], &shown);
    front_ = back_;
    back_ = (back_ + 1) % kBuffers;
    ++frameNumber_;
    inFrame_ = false;
}

void Gxm::clear(std::uint32_t color)
{
    fill(0, 0, kWidth, kHeight, color);
}

void Gxm::fill(float x, float y, float w, float h, std::uint32_t color)
{
    if (!inFrame_ || !colorVertex_ || !colorFragment_)
        return;
    auto* const corners = static_cast<float*>(frameAlloc(8 * sizeof(float)));
    if (!corners)
        return;
    const float xy[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
    std::memcpy(corners, xy, sizeof xy);
    sceGxmSetVertexProgram(context_, colorVertex_);
    sceGxmSetFragmentProgram(context_, colorFragment_);
    void* uniforms = nullptr;
    sceGxmReserveFragmentDefaultUniformBuffer(context_, &uniforms);
    const float rgba[4] = {(color & 0xff) / 255.0f, ((color >> 8) & 0xff) / 255.0f,
                           ((color >> 16) & 0xff) / 255.0f, (color >> 24) / 255.0f};
    sceGxmSetUniformDataF(uniforms, colorParam_, 0, 4, rgba);
    sceGxmSetVertexStream(context_, 0, corners);
    sceGxmDraw(context_, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, quadIndices_,
               4);
}

void Gxm::drawTexture(const SceGxmTexture& texture, float x, float y, float w, float h, float u0,
                      float v0, float u1, float v1, Draw2D how)
{
    SceGxmFragmentProgram* const fragment = how == Draw2D::Blended  ? textureBlended_
                                            : how == Draw2D::Masked ? textureMasked_
                                                                    : textureOpaque_;
    if (!inFrame_ || !textureVertex_ || !fragment)
        return;
    auto* const corners = static_cast<TexturedVertex*>(frameAlloc(4 * sizeof(TexturedVertex)));
    if (!corners)
        return;
    corners[0] = {x, y, u0, v0};
    corners[1] = {x + w, y, u1, v0};
    corners[2] = {x, y + h, u0, v1};
    corners[3] = {x + w, y + h, u1, v1};
    sceGxmSetVertexProgram(context_, textureVertex_);
    sceGxmSetFragmentProgram(context_, fragment);
    sceGxmSetFragmentTexture(context_, 0, &texture);
    sceGxmSetVertexStream(context_, 0, corners);
    sceGxmDraw(context_, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, quadIndices_,
               4);
}

void Gxm::runDialog(const std::function<bool()>& open)
{
    init();
    while (open()) {
        beginFrame();
        clear(0xff000000u);
        endFrame(true, true);
    }
}

} // namespace vita
