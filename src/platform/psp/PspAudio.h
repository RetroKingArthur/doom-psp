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
// The engine shares no state with the renderer: it sends commands through
// a queue in memory both CPUs see uncached (sharedMemory()), and makes the
// data it hands over visible with ranged cache operations (publish() here,
// acquire() on the Media Engine). The two CPUs' caches are not coherent.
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
    void* sharedMemory(std::size_t bytes) override;
    void fence() override;
    void publish(const void* data, std::size_t bytes) override;
    // (Where the Media Engine's documented memory map ends: PspSystem
    // places SoundFonts below it.)
    static constexpr std::uintptr_t kMediaEngineReach = 0x0a000000;
    void publishAll() override;
    void acquire(const void* data, std::size_t bytes) override;
    void acquireAll() override;
    void giveBackAll() override;
    void receiveAll() override;
    Data builtinSoundFont() const override;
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
    // The queue's memory (sharedMemory(): AudioShared is about 9 KB).
    static constexpr std::size_t kSharedBytes = 16 * 1024;

    bool useMediaEngine_ = false;
    bool mainCpuMixing_ = false; // -nomediaengine (emulators) only
    bool warnedHigh_ = false;    // (publish: memory past kMediaEngineReach, logged once)
    std::atomic<bool> mediaEngineActive_{false};
    bool mediaEngineStarted_ = false; // came up at start (restarted after sleep)
    std::uint64_t startedAt_ = 0;
    SceUID mainThread_ = -1; // the thread that started audio (the game's)
    void reportLate();       // a late block: what each side was doing
};

} // namespace psp
