// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspSystem.h"

#include "PspDialogs.h"
#include "SceIo.h"

#include <pspkernel.h>
#include <psploadexec.h>
#include <psploadexec_kernel.h>
#include <psppower.h>
#include <psprtc.h>
#include <psputility.h>
#include <pspwlan.h>

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>

// Custom firmware's (SystemCtrlForUser.S).
extern "C" int sctrlKernelLoadExecVSHWithApitype(int apitype, const char* file,
                                                 SceKernelLoadExecVSHParam* param);

namespace psp {

std::atomic<bool> PspSystem::quitRequested_{false};
std::atomic<unsigned> PspSystem::resumeGeneration_{0};

namespace {

// Zone sizing. Leave headroom in the newlib heap for the C++ runtime,
// file buffers and the framebuffer. On the 52 MB models the zone stops at
// 32 MB: the hardware renderer's level geometry is in the heap, and big
// maps' is several MB (Legacy of Rust's MAP13: 5.7 MB).
constexpr std::size_t kZoneMax = 32u * 1024 * 1024;
constexpr std::size_t kZoneMin = 6u * 1024 * 1024;
constexpr std::size_t kZoneStep = 1u * 1024 * 1024;
constexpr std::size_t kHeapHeadroom = 3u * 1024 * 1024;

// How long the HOME-menu exit waits for the game to shut down cleanly
// (saving its configuration) before forcing termination.
constexpr int kGracefulExitMs = 3000;

} // namespace

PspSystem::PspSystem()
{
    logMutexCreated_ = sceKernelCreateLwMutex(&logMutex_, "doom_log", PSP_LW_MUTEX_ATTR_RECURSIVE,
                                              0, nullptr) == 0;
}

void PspSystem::boot()
{
    // Doom is CPU-bound (software renderer); run at the maximum clock.
    scePowerSetClockFrequency(333, 333, 166);

    const SceUID thid = sceKernelCreateThread("doom_callbacks", &PspSystem::callbackThread, 0x11,
                                              0xFA0, PSP_THREAD_ATTR_USER, nullptr);
    if (thid >= 0)
        sceKernelStartThread(thid, 0, nullptr);
}

int PspSystem::exitCallback(int /*arg1*/, int /*arg2*/, void* /*common*/)
{
    // Ask the main loop to quit gracefully; force it if it does not.
    quitRequested_ = true;
    for (int waited = 0; waited < kGracefulExitMs; waited += 50)
        sceKernelDelayThread(50 * 1000);
    sceKernelExitGame();
    return 0;
}

int PspSystem::powerCallback(int /*unknown*/, int powerInfo, void* /*common*/)
{
    if (powerInfo & PSP_POWER_CB_RESUME_COMPLETE)
        ++resumeGeneration_;
    return 0;
}

int PspSystem::callbackThread(unsigned int /*args*/, void* /*argp*/)
{
    const int cbid = sceKernelCreateCallback("doom_exit", &PspSystem::exitCallback, nullptr);
    sceKernelRegisterExitCallback(cbid);

    const int powerCb = sceKernelCreateCallback("doom_power", &PspSystem::powerCallback, nullptr);
    scePowerRegisterCallback(-1, powerCb); // -1: any free slot
    sceKernelSleepThreadCB();
    return 0;
}

std::uint64_t PspSystem::microseconds() const
{
    return sceKernelGetSystemTimeWide();
}

void PspSystem::sleepMicroseconds(std::uint32_t us)
{
    sceKernelDelayThread(us);
}

// Largest block malloc can currently provide. The result goes through a
// volatile so the compiler cannot elide the malloc/free pair and assume
// success (it is allowed to for a result that is only null-checked).
static std::size_t largestAllocatable(std::size_t upTo)
{
    std::size_t lo = 0, hi = upTo + 1;
    while (hi - lo > 64 * 1024) {
        const std::size_t mid = lo + (hi - lo) / 2;
        void* volatile block = std::malloc(mid);
        if (block) {
            std::free(block);
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

void* PspSystem::allocateZone(std::size_t& size)
{
    // Size the zone from what is really free, so it adapts to the 24 MB
    // (PSP-1000) and 52 MB (PSP-2000 and later) models, keeping headroom
    // for everything that lives outside the zone.
    const std::size_t available = largestAllocatable(kZoneMax + kHeapHeadroom);
    // After another game the free memory can be in two pieces, the last
    // zone's and the rest: the zone takes all of the one if the other has
    // the headroom.
    if (available >= kZoneMin) {
        const std::size_t whole = std::min(available, kZoneMax) & ~(kZoneStep / 16 - 1);
        if (void* block = std::malloc(whole)) {
            const std::size_t beside = largestAllocatable(kHeapHeadroom);
            if (beside + kHeapHeadroom / 8 >= kHeapHeadroom) {
                size = whole;
                return block;
            }
            log(("zone: " + std::to_string(whole / 1024) + " KiB free in one piece, only " +
                 std::to_string(beside / 1024) + " KiB beside it\n")
                    .c_str());
            std::free(block);
        }
    }
    std::size_t want = available > kHeapHeadroom ? available - kHeapHeadroom : 0;
    want = std::min(want, kZoneMax) & ~(kZoneStep / 16 - 1);
    if (want < kZoneMin) {
        size = 0;
        return nullptr;
    }
    void* block = std::malloc(want);
    size = block ? want : 0;
    return block;
}

void PspSystem::freeZone(void* zone)
{
    std::free(zone);
}

std::size_t PspSystem::largestHeapBlock()
{
    return largestAllocatable(64u * 1024 * 1024);
}

void PspSystem::fatalError(const char* message)
{
    stopAnimation(); // (the dialog draws with the GE alone)
    log(message);
    flushLog();
    // Closed before the dialog: the player may well switch the PSP off on
    // it, and a file left open keeps its old size on the Memory Stick.
    logFile_.reset();
    showMessageDialog(message);
    sceKernelExitGame();
    std::abort();
}

bool PspSystem::hardwareAddress(std::uint8_t (&address)[6])
{
    std::uint8_t mac[8] = {}; // (the call may write past six)
    if (sceWlanGetEtherAddr(mac) < 0)
        return false;
    std::memcpy(address, mac, 6);
    return std::any_of(address, address + 6, [](std::uint8_t b) { return b != 0; });
}

std::string PspSystem::ownerName()
{
    char name[128] = {};
    if (sceUtilityGetSystemParamString(PSP_SYSTEMPARAM_ID_STRING_NICKNAME, name, sizeof(name)) < 0)
        return {};
    return name;
}

// Above the game's thread (0x20: started at once, and back to waiting on
// the Memory Stick), below the audio's and the system callbacks'.
constexpr int kBackgroundPriority = 0x18;
constexpr int kBackgroundStack = 32 * 1024;

int PspSystem::backgroundEntry(SceSize /*args*/, void* argp)
{
    (*static_cast<PspSystem**>(argp))->backgroundJob_();
    sceKernelExitThread(0);
    return 0;
}

void PspSystem::startBackground(const std::function<void()>& job)
{
    finishBackground();
    backgroundJob_ = job;
    backgroundThread_ =
        sceKernelCreateThread("doom_background", &PspSystem::backgroundEntry, kBackgroundPriority,
                              kBackgroundStack, PSP_THREAD_ATTR_USER, nullptr);
    if (backgroundThread_ < 0) {
        // (No thread: done here, now.)
        backgroundThread_ = -1;
        backgroundJob_();
        backgroundJob_ = nullptr;
        return;
    }
    PspSystem* self = this;
    sceKernelStartThread(backgroundThread_, sizeof(self), &self);
}

void PspSystem::finishBackground()
{
    if (backgroundThread_ < 0)
        return;
    sceKernelWaitThreadEnd(backgroundThread_, nullptr);
    sceKernelDeleteThread(backgroundThread_);
    backgroundThread_ = -1;
    backgroundJob_ = nullptr;
}

// Above the game's thread and the background writer's (a frame on time
// whatever they do), below the audio's and the system callbacks'.
constexpr int kAnimationPriority = 0x16;
constexpr int kAnimationStack = 32 * 1024;

int PspSystem::animationEntry(SceSize /*args*/, void* argp)
{
    PspSystem& self = **static_cast<PspSystem**>(argp);
    while (!self.animationStop_) {
        const SceUInt64 began = sceKernelGetSystemTimeWide();
        self.animationFrame_();
        const auto spent = static_cast<int>(sceKernelGetSystemTimeWide() - began);
        // (Asleep until the next frame: the game's thread runs meanwhile.)
        sceKernelDelayThread(static_cast<SceUInt>(std::max(1000, self.animationPeriodUs_ - spent)));
    }
    sceKernelExitThread(0);
    return 0;
}

bool PspSystem::startAnimation(void (*frame)(), int periodMs)
{
    stopAnimation();
    animationFrame_ = frame;
    animationPeriodUs_ = periodMs * 1000;
    animationStop_ = false;
    animationThread_ =
        sceKernelCreateThread("doom_animation", &PspSystem::animationEntry, kAnimationPriority,
                              kAnimationStack, PSP_THREAD_ATTR_USER, nullptr);
    if (animationThread_ < 0) {
        animationThread_ = -1;
        return false;
    }
    PspSystem* self = this;
    sceKernelStartThread(animationThread_, sizeof(self), &self);
    return true;
}

void PspSystem::stopAnimation()
{
    if (animationThread_ < 0)
        return;
    animationStop_ = true;
    sceKernelWaitThreadEnd(animationThread_, nullptr);
    sceKernelDeleteThread(animationThread_);
    animationThread_ = -1;
}

void PspSystem::exit()
{
    finishBackground(); // (a file half written: finished first; the wheel turning)
    stopAnimation();
    flushLog();
    logFile_.reset();
    sceKernelExitGame();
    std::abort();
}

void PspSystem::restart()
{
    finishBackground(); // (a file half written: finished first; the wheel turning)
    stopAnimation();
    // (The PSP's clock runs on across the restart: the next run's log says
    // when it started and showed its wheel, against this.)
    log(("restart: loading " + executablePath_ + " at " +
         std::to_string(sceKernelGetSystemTimeWide() / 1000) + " ms\n")
            .c_str());
    flushLog();
    logFile_.reset();
    if (!executablePath_.empty()) {
        // Relaunch our own EBOOT through the system loader.
        SceKernelLoadExecParam param{};
        param.size = sizeof(param);
        param.args = static_cast<SceSize>(executablePath_.size() + 1);
        param.argp = const_cast<char*>(executablePath_.c_str());
        // Custom firmware's loader first: a user-mode program may not
        // start one from the Memory Stick itself. As ARK's own menu does:
        // apitype 0x141 (a homebrew on the Memory Stick; 0x152 on a PSP
        // Go's internal storage), key "game".
        SceKernelLoadExecVSHParam vsh{};
        vsh.size = sizeof(vsh);
        vsh.args = static_cast<SceSize>(executablePath_.size() + 1);
        vsh.argp = const_cast<char*>(executablePath_.c_str());
        vsh.key = "game";
        const int apitype = executablePath_.rfind("ef0:", 0) == 0 ? 0x152 : 0x141;
        const int viaFirmware =
            sctrlKernelLoadExecVSHWithApitype(apitype, executablePath_.c_str(), &vsh);
        // Returned: it failed. Then the system's own (an emulator's).
        const int viaSystem = sceKernelLoadExec(executablePath_.c_str(), &param);
        // Both failed: said in the log (closed: appended to).
        char line[96];
        std::snprintf(line, sizeof(line),
                      "restart: failed: custom firmware's loader %08x, sceKernelLoadExec %08x\n",
                      static_cast<unsigned>(viaFirmware), static_cast<unsigned>(viaSystem));
        const sceio::Handle fd =
            logOpened_ && logging_ ? sceio::open(logPath_, sceio::Open::Append) : -1;
        if (fd >= 0) {
            sceio::write(fd, line, std::strlen(line));
            sceio::close(fd);
        }
    }
    // LoadExec only returns on failure.
    sceKernelExitGame();
    std::abort();
}

// Each write to the Memory Stick holds the calling thread up for a few
// milliseconds and wears its flash: during play messages wait in memory
// and go out together, at a level load, past kLogFlushBytes, or on exit.
constexpr std::size_t kLogFlushBytes = 8 * 1024;

void PspSystem::log(const char* message)
{
    std::fputs(message, stdout);
    std::fflush(stdout);
    if (logMutexCreated_)
        sceKernelLockLwMutex(&logMutex_, 1, nullptr);
    logPending_ += message;
    const bool full = logPending_.size() >= kLogFlushBytes;
    if (logMutexCreated_)
        sceKernelUnlockLwMutex(&logMutex_, 1);
    if (full)
        flushLog();
}

void PspSystem::openLog()
{
    logOpened_ = true;
    if (!logFiles_ || logFolder_.empty())
        return;
    logFiles_->makeDirectory(logFolder_.substr(0, logFolder_.size() - 1));
    // (Switching games in the launcher starts the program again: the runs
    // before kept.)
    sceio::removeFile(logFolder_ + "doom.2.log");
    sceio::rename(logFolder_ + "doom.1.log", logFolder_ + "doom.2.log");
    sceio::rename(logPath_, logFolder_ + "doom.1.log");
    logFile_ = logFiles_->open(logPath_, platform::File::Mode::Write);
}

void PspSystem::flushLog()
{
    if (logMutexCreated_)
        sceKernelLockLwMutex(&logMutex_, 1, nullptr);
    if (logging_ && !logPending_.empty() && !logOpened_)
        openLog();
    if (logFile_ && logging_ && !logPending_.empty())
        logFile_->write(logPending_.data(), logPending_.size());
    logPending_.clear(); // (not logging: dropped)
    if (logMutexCreated_)
        sceKernelUnlockLwMutex(&logMutex_, 1);
}

} // namespace psp
