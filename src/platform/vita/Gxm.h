// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Vita's GPU (GXM), as the PSP's GuContext is the PSP's: one context,
// its memory taken once, frames handed over without waiting for them.
//
//  * Memory: pools made at start and kept (GPU memory is mapped once): video
//    memory (CDRAM) for the screens and textures that stay, main memory for
//    what changes each frame.
//  * Frames: the CPU fills frame N's part of a ring (vertices, the frame's
//    texture, palettes) while the GPU draws N-1 and the display shows N-2.
//    A part is written again only once the GPU said it was done with it (a
//    notification at the end of its scene): normally long since, so the CPU
//    never waits; else it waits there, not on each frame.
//  * Shaders: Cg, built into the program as text, compiled on the Vita
//    (libvcg, nothing of Sony's) the first time and kept on the card
//    (SHADERS/), loaded as they are after.
//
#pragma once

#include <psp2/gxm.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace vita {

class Gxm
{
public:
    static constexpr int kWidth = 960;
    static constexpr int kHeight = 544;
    static constexpr int kStride = 960; // the screens' rows, in pixels
    // Screens: one shown, one waiting to be, one drawn.
    static constexpr int kBuffers = 3;
    // The ring's parts: as many as frames can be under way at once.
    static constexpr int kFrames = 3;

    static Gxm& instance();

    // Starts the GPU (again: nothing).
    void init();
    // Where compiled shaders are kept (a folder, '/' at its end; "": none),
    // and where messages go (the log), both before init.
    void setShaderFolder(const char* folder) { shaderFolder_ = folder; }
    void setLog(void (*log)(const char*)) { log_ = log; }
    bool started() const { return context_ != nullptr; }
    // Its programs made: frames can be drawn. Else what went wrong.
    bool ready() const { return textureVertex_ && textureOpaque_ && textureBlended_; }
    const std::string& error() const { return error_; }

    SceGxmContext* context() const { return context_; }
    SceGxmShaderPatcher* patcher() const { return patcher_; }

    // A frame: begun on the next screen (its part of the ring freed for it,
    // waited for only if the GPU is that far behind), ended and queued to
    // be shown (`vsync`: at a display refresh, waited for; else at the next
    // without waiting). `dialog`: the system's dialog drawn over it.
    void beginFrame();
    void endFrame(bool vsync, bool dialog = false);
    bool inFrame() const { return inFrame_; }

    // Memory for this frame only (main memory, the GPU reading it), aligned
    // (a power of two). nullptr: the frame's part is full.
    void* frameAlloc(std::size_t bytes, std::size_t align = 16);
    // Video memory kept (until the program ends), for textures.
    void* videoAlloc(std::size_t bytes, std::size_t align = 256);
    // A block of its own the GPU reads (video memory, else main memory),
    // kept: a pool its owner divides (the 3D view's textures).
    void* mapBlock(std::size_t bytes);
    // Frames begun so far (what the GPU may still read: the last kFrames').
    unsigned frameNumber() const { return frameNumber_; }

    // The whole screen in one colour (0xAABBGGRR): a frame's first draw.
    void clear(std::uint32_t color);
    // A rectangle in one colour (pixels).
    void fill(float x, float y, float w, float h, std::uint32_t color);
    // How a 2D texture is drawn: over what is there, blended by its alpha,
    // or its see-through texels (alpha 0) left out.
    enum class Draw2D
    {
        Opaque,
        Blended,
        Masked,
    };
    // A rectangle of a texture (u0..u1 x v0..v1, 0..1) drawn at x, y, w, h
    // on the screen (pixels).
    void drawTexture(const SceGxmTexture& texture, float x, float y, float w, float h, float u0,
                     float v0, float u1, float v1, Draw2D how);
    // The 2D's state again (after a 3D scene): the whole screen's viewport,
    // no depth test, the stencil left alone.
    void use2D();

    // A program from Cg source, compiled (or read from the card) and
    // registered with the patcher. nullptr, and the log says why, if it
    // fails.
    SceGxmShaderPatcherId program(const char* name, const char* source);

    // Frames with only the system's dialog, until `open` is false.
    void runDialog(const std::function<bool()>& open);
    // A line for the log (the engine's, once it is set).
    void log(const char* message) const;

    // What the last beginFrame waited for the GPU (microseconds).
    std::uint32_t lastWaitMicros() const { return waitMicros_; }

private:
    Gxm() = default;
    void createPrograms();

    SceGxmContext* context_ = nullptr;
    SceGxmRenderTarget* renderTarget_ = nullptr;
    SceGxmShaderPatcher* patcher_ = nullptr;
    SceGxmColorSurface surfaces_[kBuffers] = {};
    void* surfaceData_[kBuffers] = {};
    SceGxmSyncObject* syncs_[kBuffers] = {};
    SceGxmDepthStencilSurface depth_ = {};
    void* depthData_ = nullptr;
    int back_ = 0;  // the screen being drawn
    int front_ = 0; // the one shown (or queued)

    // The ring: kFrames parts, one a frame, each with its notification.
    std::uint8_t* ring_ = nullptr;
    std::size_t partBytes_ = 0;
    std::size_t partUsed_ = 0;
    int part_ = 0;
    SceGxmNotification done_[kFrames] = {};
    unsigned frameNumber_ = 0;
    bool partPending_[kFrames] = {};

    // Video memory kept: a pool, used from the start.
    std::uint8_t* video_ = nullptr;
    std::size_t videoBytes_ = 0;
    std::size_t videoUsed_ = 0;

    bool inFrame_ = false;
    std::uint32_t waitMicros_ = 0;
    const char* shaderFolder_ = "";
    void (*log_)(const char*) = nullptr;
    // A failure: logged and kept for error().
    void fail(const std::string& message);
    std::string error_;

    // The 2D's programs: a coloured rectangle (clear), a texture's, opaque
    // and blended.
    SceGxmVertexProgram* colorVertex_ = nullptr;
    SceGxmFragmentProgram* colorFragment_ = nullptr;
    const SceGxmProgramParameter* colorParam_ = nullptr;
    SceGxmVertexProgram* textureVertex_ = nullptr;
    SceGxmFragmentProgram* textureOpaque_ = nullptr;
    SceGxmFragmentProgram* textureBlended_ = nullptr;
    SceGxmFragmentProgram* textureMasked_ = nullptr;
    std::uint16_t* quadIndices_ = nullptr; // 0 1 2 3, a strip
};

} // namespace vita
