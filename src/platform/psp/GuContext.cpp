// SPDX-License-Identifier: GPL-2.0-or-later
#include "GuContext.h"

#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>

namespace psp {

namespace {

// The frame's display list (the 2D frame, and a call to the scene list),
// and the 3D scene's list (commands plus its vertex data and CLUTs). Both
// 64-byte aligned as the GE requires.
constexpr std::size_t kDisplayListBytes = 256 * 1024;
alignas(64) unsigned int g_displayList[kDisplayListBytes / sizeof(unsigned int)];
// (The scene's, recorded in chunks, each going to the GE as soon as it is
// full so that the GE draws while the CPU records the next: memory given
// by its owner, setSceneList.)

// Kept free at the end of the list for the commands that close a frame.
constexpr std::size_t kListReserve = 16 * 1024;

// Above the game's thread (0x20): a frame is shown as soon as the GE has
// drawn it. Asleep otherwise (on its semaphore, the GE, the refresh).
constexpr int kFlipPriority = 0x1f;
constexpr int kFlipStack = 4 * 1024;

// VRAM layout (offsets relative to the start of VRAM):
//   [0x000000) draw buffer    512*272*4 (32-bit colour)
//   [0x088000) display buffer 512*272*4
//   [0x110000) depth buffer   512*272*2 (used by the 3D renderer)
//   [0x154000) kept frame     512*272*4 (the melt's: what was on the screen)
//   [0x1dc000) free, to 0x200000
// From the kept frame on, PspTextureCache keeps textures (the kept frame's
// part only while no melt shows it).
constexpr unsigned kFrameBytes = GuContext::kBufferWidth * GuContext::kScreenHeight * 4;
constexpr unsigned kDepthBytes = GuContext::kBufferWidth * GuContext::kScreenHeight * 2;
void* const kDrawBuffer = reinterpret_cast<void*>(0);
void* const kDispBuffer = reinterpret_cast<void*>(kFrameBytes);
void* const kDepthBuffer = reinterpret_cast<void*>(2 * kFrameBytes);
void* const kKeptBuffer = reinterpret_cast<void*>(2 * kFrameBytes + kDepthBytes);
static_assert(2 * kFrameBytes + kDepthBytes + kFrameBytes <= 0x200000, "VRAM: 2 MiB");

} // namespace

GuContext& GuContext::instance()
{
    static GuContext ctx;
    return ctx;
}

void GuContext::init()
{
    if (initialized_)
        return;

    sceGuInit();
    sceGuStart(GU_DIRECT, g_displayList);
    sceGuDrawBuffer(GU_PSM_8888, kDrawBuffer, kBufferWidth);
    drawBuffer_ = kDrawBuffer;
    sceGuDispBuffer(kScreenWidth, kScreenHeight, kDispBuffer, kBufferWidth);
    sceGuDepthBuffer(kDepthBuffer, kBufferWidth);
    // Depth testing is enabled only while a 3D scene is drawn.
    sceGuOffset(2048 - kScreenWidth / 2, 2048 - kScreenHeight / 2);
    sceGuViewport(2048, 2048, kScreenWidth, kScreenHeight);
    sceGuScissor(0, 0, kScreenWidth, kScreenHeight);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_BLEND);
    sceGuShadeModel(GU_FLAT);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    initialized_ = true;

    // The flip thread (endFrameAndPresentLater), once a run: its semaphores
    // kept before it starts (it runs at once, above this thread).
    if (flipRequest_ < 0) {
        const SceUID request = sceKernelCreateSema("doom_flip", 0, 0, 1, nullptr);
        const SceUID done = sceKernelCreateSema("doom_flipped", 0, 0, 1, nullptr);
        const SceUID thread =
            request >= 0 && done >= 0
                ? sceKernelCreateThread("doom_flip", &GuContext::flipEntry, kFlipPriority,
                                        kFlipStack, PSP_THREAD_ATTR_USER, nullptr)
                : -1;
        if (thread >= 0) {
            flipRequest_ = request;
            flipDone_ = done;
            if (sceKernelStartThread(thread, 0, nullptr) < 0)
                flipRequest_ = flipDone_ = -1;
        }
    }
}

void GuContext::shutdown()
{
    if (!initialized_)
        return;
    waitPresented();
    sceGuTerm();
    initialized_ = false;
}

void GuContext::beginFrame(bool clear, std::uint32_t clearColor)
{
    waitPresented(); // (the back buffer is the GE's again once the last is shown)
    sceGuStart(GU_DIRECT, g_displayList);
    frameOpen_ = true;
    openFrame_ = ++framesBegun_;
    if (clear) {
        sceGuClearColor(clearColor);
        sceGuClear(GU_COLOR_BUFFER_BIT);
    }
    // The scene's chunks were queued before this list; it runs after them.
    scenePending_ = false;
}

void GuContext::beginSceneList(bool hold)
{
    waitPresented();
    holdScene_ = hold;
    // Send lists: drawing commands do not notify the GE one by one (no
    // system call per draw, as a direct list makes); each chunk is queued
    // whole.
    sceneChunk_ = 0;
    sceGuStart(GU_SEND, sceneChunk(sceneChunk_));
    recordingScene_ = true;
    // Only direct lists set the draw target when they start, and the scene
    // runs before this frame's direct list: aim it at the back buffer, or it
    // would draw into the buffer on screen.
    sceGuDrawBufferList(GU_PSM_8888, drawBuffer_, kBufferWidth);
}

void GuContext::submitSceneChunk()
{
    const int size = sceGuFinish();
    // The CPU wrote commands, vertices and CLUTs through the data cache;
    // one writeback per chunk makes them visible to the GE.
    sceKernelDcacheWritebackRange(sceneChunk(sceneChunk_), static_cast<unsigned>(size));
    if (!holdScene_)
        sceGuSendList(GU_TAIL, sceneChunk(sceneChunk_), nullptr);
}

bool GuContext::ensureSceneSpace(std::size_t bytes)
{
    if (!recordingScene_ || bytes <= listRemaining())
        return true;
    if (sceneChunk_ + 1 >= kSceneChunks)
        return false;
    submitSceneChunk();
    ++sceneChunk_;
    sceGuStart(GU_SEND, sceneChunk(sceneChunk_));
    return bytes <= listRemaining();
}

bool GuContext::drainScene()
{
    if (!recordingScene_ || holdScene_ || sceneChunk_ + 1 >= kSceneChunks)
        return false;
    submitSceneChunk();
    // (Only this scene's chunks are queued: the last frame was presented.)
    sceGeDrawSync(PSP_GE_LIST_DONE);
    ++sceneChunk_;
    sceGuStart(GU_SEND, sceneChunk(sceneChunk_));
    return true;
}

void GuContext::endSceneList()
{
    submitSceneChunk();
    if (holdScene_)
        for (int i = 0; i <= sceneChunk_; ++i)
            sceGuSendList(GU_TAIL, sceneChunk(i), nullptr);
    recordingScene_ = false;
    scenePending_ = true;
    sceneFollowedBy_ = framesBegun_ + 1;
}

std::size_t GuContext::listRemaining() const
{
    const std::size_t capacity = recordingScene_ ? kSceneChunkBytes : kDisplayListBytes;
    const auto used = static_cast<std::size_t>(sceGuCheckList());
    return used + kListReserve < capacity ? capacity - used - kListReserve : 0;
}

void* GuContext::allocate(std::size_t bytes)
{
    // Round up and over-allocate so the block can be 16-byte aligned (CLUTs
    // and textures need it; vertices only need 4).
    const std::size_t padded = (bytes + 15) & ~std::size_t{15};
    if (padded + 16 > listRemaining())
        return nullptr;
    auto* raw = static_cast<std::uint8_t*>(sceGuGetMemory(static_cast<int>(padded + 16)));
    const auto address = reinterpret_cast<std::uintptr_t>(raw);
    return raw + ((16 - (address & 15)) & 15);
}

void GuContext::endFrame()
{
    frameOpen_ = false;
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    framesDone_ = openFrame_;
}

void GuContext::waitScenesDone()
{
    // (A frame follows each scene; at most a second, then the GE drained.)
    for (int waited = 0; framesDone_ < sceneFollowedBy_; ++waited) {
        if (waited == 1000) {
            sceGeDrawSync(PSP_GE_LIST_DONE);
            break;
        }
        sceKernelDelayThread(1000);
    }
}

void* GuContext::shownBuffer() const
{
    return drawBuffer_ == kDrawBuffer ? kDispBuffer : kDrawBuffer;
}

void* GuContext::keptBuffer()
{
    return kKeptBuffer;
}

void* GuContext::frameCopyBuffer()
{
    return kDepthBuffer;
}

void* GuContext::spareVram()
{
    return kKeptBuffer;
}

std::size_t GuContext::spareVramBytes()
{
    return 0x200000 - reinterpret_cast<std::uintptr_t>(kKeptBuffer);
}

std::size_t GuContext::keptBufferBytes()
{
    return kFrameBytes;
}

void GuContext::present(bool vsync)
{
    swap(vsync && sceDisplayGetVcount() == lastVcount_);
    lastVcount_ = sceDisplayGetVcount();
}

int GuContext::flipEntry(unsigned int /*args*/, void* /*argp*/)
{
    GuContext& gu = instance();
    for (;;) {
        sceKernelWaitSema(gu.flipRequest_, 1, nullptr);
        sceGeDrawSync(PSP_GE_LIST_DONE); // (the frame's list drawn)
        gu.framesDone_ = gu.flipFrame_;
        gu.present(gu.flipVsync_);
        sceKernelSignalSema(gu.flipDone_, 1);
    }
    return 0;
}

void GuContext::endFrameAndPresentLater(bool vsync)
{
    if (flipRequest_ < 0) {
        // (No thread: as endFrame and present.)
        endFrame();
        present(vsync);
        return;
    }
    frameOpen_ = false;
    sceGuFinish();
    flipVsync_ = vsync;
    flipFrame_ = openFrame_;
    flipPending_ = true;
    sceKernelSignalSema(flipRequest_, 1);
}

void GuContext::waitPresented()
{
    if (!flipPending_)
        return;
    sceKernelWaitSema(flipDone_, 1, nullptr);
    flipPending_ = false;
}

void GuContext::swap(bool vsync)
{
    if (vsync)
        sceDisplayWaitVblankStart();
    drawBuffer_ = sceGuSwapBuffers();
}

void GuContext::runModal(const std::function<bool()>& step)
{
    init();
    waitPresented();
    // A dialog can be opened while the engine has a frame open (a 3D scene
    // waiting for its HUD): run that list to completion first, as lists
    // cannot nest.
    if (frameOpen_)
        endFrame();
    if (scenePending_) {
        // A scene is queued without a frame to show it: let it finish.
        sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
        scenePending_ = false;
        sceneFollowedBy_ = 0; // (none waiting on the GE now)
    }
    // The dialog draws with the GE as it likes: VRAM past the buffers may
    // not hold what it did.
    ++vramGeneration_;
    for (;;) {
        beginFrame(true);
        endFrame();
        const bool keepGoing = step();
        swap(true);
        if (!keepGoing)
            break;
    }
}

} // namespace psp
