// SPDX-License-Identifier: GPL-2.0-or-later
//
// Streams audio from an AudioSource through a hardware PCM channel.
//
// A dedicated high-priority kernel thread hands fixed-size blocks to
// sceAudioOutputPannedBlocking, which blocks until the hardware has consumed
// the previous block; that gives natural pacing without timers. Two buffers
// alternate so the next block is produced while the current one plays.
//
// The blocks are produced either on that thread, or -- when enabled and
// available -- on the Media Engine, the PSP's second CPU (see
// PspMediaEngine.cpp), which takes the mixing and music synthesis off the
// main CPU entirely. The audio thread then only passes finished blocks to
// the hardware, and falls back to producing them itself if the Media Engine
// fails to start or stops delivering.
//
// Engine/audio exclusion: a kernel lightweight mutex against the audio
// thread, plus, while the Media Engine runs, the lock shared with
// it and a data cache flush on each side (the two CPUs' caches are not
// coherent).
//
#pragma once

#include "../Platform.h"

#include <pspthreadman.h>

#include <atomic>
#include <cstdint>

namespace psp {

class PspAudio final : public platform::Audio
{
public:
    static constexpr int kBlockFrames = 512; // ~11.6 ms at 44.1 kHz

    PspAudio();
    ~PspAudio() override;

    void setUseCoprocessor(bool use) override { useMediaEngine_ = use; }
    bool usesCoprocessor() const override { return mediaEngineActive_; }

    bool start(platform::AudioSource& source, int sampleRate) override;
    void stop() override;
    int sampleRate() const override { return sampleRate_; }
    void lock() override;
    void unlock() override;
    std::uint32_t busyMicros() const override { return busyMicros_.load(); }

private:
    static int threadEntry(SceSize args, void* argp);
    void threadLoop();
    void renderLocally(std::int16_t* block);
    // After the console slept, the `attempt`-th time (true: it is back).
    bool restartMediaEngine(int attempt);
    void stopMediaEngine(const char* reason); // taken for dead: no audio from then on

    platform::AudioSource* source_ = nullptr;
    int sampleRate_ = 44100;
    int channel_ = -1;
    SceUID thread_ = -1;
    std::atomic<bool> running_{false};
    std::atomic<std::uint32_t> busyMicros_{0}; // 32-bit: no 64-bit atomics on the PSP
    std::uint32_t lateBlocks_ = 0; // Media Engine blocks replaced by silence (audio thread)
    SceLwMutexWorkarea mutex_{};
    bool mutexCreated_ = false;

    bool useMediaEngine_ = false;
    bool mainCpuMixing_ = false; // -nomediaengine (emulators) only
    std::atomic<bool> mediaEngineActive_{false};
    bool mediaEngineStarted_ = false; // came up at start (restarted after sleep)
    int lockDepth_ = 0;               // engine-side nesting (under mutex_)
    bool holdsMeLock_ = false;        // this side holds the lock shared with the Media Engine

    // Diagnostics for late blocks (read by the audio thread without the
    // lock; approximate is enough): who on this side took the Media Engine
    // mutex (the return address of the outermost lock(), see doom.map) and
    // since when (0: not held), and the longest hold so far.
    volatile std::uint32_t holder_ = 0;
    volatile std::uint32_t heldSince_ = 0; // low 32 bits of the system clock
    volatile std::uint32_t longestHold_ = 0;
    // The lock this minute (the log): times taken, the game's wait for the
    // Media Engine in all and at most, the cache flushes' time (us).
    volatile std::uint32_t lockCount_ = 0;
    volatile std::uint32_t lockWaitMicros_ = 0;
    volatile std::uint32_t lockWaitMax_ = 0;
    volatile std::uint32_t flushMicros_ = 0;
    volatile std::uint32_t longestHolder_ = 0;
    volatile std::uint32_t longestRelease_ = 0; // of the longest hold: in the release call
    volatile bool releasing_ = false;           // in unlock's release call now
    std::uint64_t startedAt_ = 0;
    SceUID mainThread_ = -1; // the thread that started audio (the game's)
    void reportLate();       // a late block: what each side was doing
    void reportLongHold(std::uint32_t held, std::uint32_t releasing);
    int longHolds_ = 0;
};

} // namespace psp
