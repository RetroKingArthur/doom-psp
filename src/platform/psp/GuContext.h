// SPDX-License-Identifier: GPL-2.0-or-later
//
// Owns the PSP Graphics Engine: VRAM layout, the display list and buffer
// swapping. Shared by the game renderer (PspVideo) and the native system
// dialogs (OSK, message box), which need a running GU frame loop to draw on.
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace psp {

class GuContext
{
public:
    static constexpr int kScreenWidth = 480;
    static constexpr int kScreenHeight = 272;
    static constexpr int kBufferWidth = 512; // VRAM stride in pixels

    static GuContext& instance();

    void init();
    void shutdown();
    bool initialized() const { return initialized_; }

    // Opens a display list for the back buffer. Optionally clears it.
    void beginFrame(bool clear, std::uint32_t clearColor = 0xff000000);
    // Closes the list and waits for the GE to finish executing it.
    void endFrame();
    // True between beginFrame() and endFrame().
    bool frameOpen() const { return frameOpen_; }

    // Records the 3D scene (no frame open) in chunks queued to the GE as
    // they fill, so it draws while the rest is recorded. The next frame's
    // list runs after it.
    // `hold`: chunks are sent only when the scene ends (a diagnostic).
    void beginSceneList(bool hold = false);
    void endSceneList();
    bool scenePending() const { return scenePending_; }
    // Makes room for `bytes` in the scene being recorded (starting a new
    // chunk if needed); false when the scene buffer is full.
    bool ensureSceneSpace(std::size_t bytes);
    // Sends what the scene has recorded so far and waits for the GE to draw
    // it, recording on in the next chunk: what it read (vertices) may then
    // be written again. False (nothing done) when the scene is held, or no
    // chunk is left.
    bool drainScene();

    // Bytes still free in the list being recorded.
    std::size_t listRemaining() const;

    // Memory inside the list being recorded, 16-byte aligned, valid until
    // the frame has been executed (vertices, CLUTs). nullptr when the list is
    // full. The CPU writes it through the data cache: write it back before
    // the GE reads it (the scene list is written back as a whole).
    void* allocate(std::size_t bytes);
    // The buffer on the screen (VRAM offset), and room past the depth
    // buffer for a copy of it (keepShownFrame), both 512 x 272, 32-bit.
    void* shownBuffer() const;
    static void* keptBuffer();
    // A frame with no 3D scene drawn under it (PspVideo::presentFrame) is
    // copied here, the depth buffer (only a scene uses it, and clears it
    // first): VRAM offset, kFrameCopyBytes of it.
    static void* frameCopyBuffer();
    static constexpr std::size_t kFrameCopyBytes = kBufferWidth * kScreenHeight * 2;
    // VRAM from the kept frame to the end (VRAM offsets): the kept frame
    // while a melt shows it, the rest free. PspTextureCache keeps textures
    // there.
    static void* spareVram();
    static std::size_t spareVramBytes();
    static std::size_t keptBufferBytes();
    // Changes when something else may have drawn into the spare VRAM (a
    // system dialog's frames).
    unsigned vramGeneration() const { return vramGeneration_; }
    // Presents the back buffer.
    void swap(bool vsync);

    // Runs a frame loop until `step` returns false. Each iteration clears
    // the screen, then calls `step` (where utility dialogs update/draw),
    // then swaps with vsync. Used for blocking native dialogs.
    void runModal(const std::function<bool()>& step);

private:
    GuContext() = default;

    void submitSceneChunk();

    bool initialized_ = false;
    bool frameOpen_ = false;
    bool recordingScene_ = false;
    int sceneChunk_ = 0;
    bool holdScene_ = false;
    void* drawBuffer_ = nullptr; // VRAM offset of the back buffer
    bool scenePending_ = false;
    unsigned vramGeneration_ = 0;
};

} // namespace psp
