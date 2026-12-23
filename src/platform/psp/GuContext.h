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

    // The 3D scene's list memory, kSceneListBytes, 64-byte aligned: its
    // owner's (PspRenderer3D), given while scenes are drawn; none (null), no
    // scene may be recorded. waitScenesDone: until the GE has run every
    // scene sent (a frame begun after it has been drawn), so that memory
    // can be let go; from any thread, while none is being recorded.
    static constexpr std::size_t kSceneChunkBytes = 64 * 1024;
    static constexpr int kSceneChunks = 16;
    static constexpr std::size_t kSceneListBytes = kSceneChunkBytes * kSceneChunks;
    void setSceneList(void* memory) { sceneList_ = static_cast<unsigned int*>(memory); }
    void waitScenesDone();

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
    // Presents it as a frame of the game's: at the next display refresh
    // when `vsync` and the last frame came within one refresh, else at once
    // (a level too much for 60 frames a second runs at what it can, 50 say,
    // not at 30).
    void present(bool vsync);
    // Closes the frame's list without waiting for it: the flip thread waits
    // for the GE to finish it and presents it (present(vsync)) while the
    // caller goes on. Only for a frame the GE draws from VRAM alone: the CPU
    // may write main memory at once. Everything that uses the GE or the
    // display waits for it first (waitPresented).
    void endFrameAndPresentLater(bool vsync);
    // Waits for a frame endFrameAndPresentLater handed over to be shown.
    void waitPresented();

    // Runs a frame loop until `step` returns false. Each iteration clears
    // the screen, then calls `step` (where utility dialogs update/draw),
    // then swaps with vsync. Used for blocking native dialogs.
    void runModal(const std::function<bool()>& step);

private:
    GuContext() = default;

    void submitSceneChunk();
    unsigned int* sceneChunk(int index) const
    {
        return sceneList_ + index * (kSceneChunkBytes / sizeof(unsigned int));
    }
    static int flipEntry(unsigned int args, void* argp);

    // The flip thread's: a frame to present (its vsync), and its being shown.
    int flipRequest_ = -1; // SceUID semaphores
    int flipDone_ = -1;
    volatile bool flipVsync_ = false;
    volatile bool flipPending_ = false;
    unsigned lastVcount_ = 0; // present's: the refresh the last frame was shown at

    bool initialized_ = false;
    bool frameOpen_ = false;
    bool recordingScene_ = false;
    int sceneChunk_ = 0;
    bool holdScene_ = false;
    void* drawBuffer_ = nullptr; // VRAM offset of the back buffer
    bool scenePending_ = false;
    unsigned vramGeneration_ = 0;
    unsigned int* sceneList_ = nullptr;
    // Frames numbered as begun, and the last the GE has drawn (frames run
    // one after another); the first frame begun after the last scene sent.
    // (The GE runs its lists in order: that frame drawn, the scene was.)
    unsigned framesBegun_ = 0;
    unsigned openFrame_ = 0;
    unsigned flipFrame_ = 0;
    volatile unsigned framesDone_ = 0;
    unsigned sceneFollowedBy_ = 0;
};

} // namespace psp
