// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspAudio.h"

#include "PspMediaEngine.h"
#include "PspSystem.h"

#include <psputils.h>

#include <pspaudio.h>
#include <pspkernel.h>

#include <cstdio>
#include <cstring>

namespace psp {

namespace {

alignas(64) std::int16_t g_blocks[2][PspAudio::kBlockFrames * 2];

// Higher priority (lower number) than the main thread (0x20), and the
// system callbacks' (0x11), so a block is never handed over late because a
// long frame (20 ms and more in big maps) held the CPU: it mostly waits.
constexpr int kThreadPriority = 0x10;
constexpr int kThreadStack = 16 * 1024;

static_assert(PspAudio::kBlockFrames == mediaengine::kBlockFrames, "block sizes must match");

// The audio is the Media Engine's, or there is none: the main CPU never
// mixes (it has the game to run), except with -nomediaengine, for emulators
// that cannot run the Media Engine.
//
// A block takes ~11.6 ms to play. One the Media Engine has not finished by
// then is late: silence plays in its place and it is waited for again.
constexpr std::uint32_t kMediaEngineBlockWaitMicros = 15000;
// After a sleep, a Media Engine that does not answer: reset again, this
// many times in all, this long apart.
constexpr int kRestartTries = 5;
constexpr unsigned kRestartRetryMicros = 100 * 1000;
// Before a sleep: how long the Media Engine may take to park (a block takes
// a few ms), and how long it stays parked if no sleep comes.
constexpr std::uint32_t kParkWaitMicros = 50 * 1000;
constexpr std::uint64_t kParkedMostMicros = 3 * 1000 * 1000;

alignas(64) std::int16_t g_silence[PspAudio::kBlockFrames * 2];

void log(const char* message)
{
    platform::system().log(message);
}

} // namespace

extern "C" const unsigned char g_builtinSoundFont[];
extern "C" const unsigned char g_builtinSoundFontEnd[];

PspAudio::PspAudio() = default;

platform::Audio::Data PspAudio::builtinSoundFont() const
{
    return {g_builtinSoundFont,
            static_cast<std::size_t>(g_builtinSoundFontEnd - g_builtinSoundFont)};
}

PspAudio::~PspAudio()
{
    stop();
}

// The queue the engine and the renderer share (sound/audio/AudioQueue.h):
// seen by both CPUs as written, through the uncached view of the memory.
void* PspAudio::sharedMemory(std::size_t bytes)
{
    alignas(64) static std::uint8_t pool[kSharedBytes];
    static std::size_t used = 0;
    bytes = (bytes + 63) & ~std::size_t{63};
    if (used + bytes > sizeof(pool))
        return nullptr;
    std::uint8_t* p = pool + used;
    used += bytes;
    // (No line of it left in this CPU's cache, to be written back over it.)
    sceKernelDcacheWritebackInvalidateRange(p, bytes);
    return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(p) | 0x40000000u);
}

void PspAudio::fence()
{
    asm volatile("sync" ::: "memory");
}

// The game's side (the main CPU): its writes past its cache, to memory.
void PspAudio::publish(const void* data, std::size_t bytes)
{
    if (data && bytes && !mainCpuMixing_)
        sceKernelDcacheWritebackRange(data, bytes);
    // The Media Engine's memory map, as documented, ends at 0x0A000000 (the
    // PSP-1000's 32 MB); the later models' other 32 MB is above it. What it
    // is given there is said in the log (once), in case it cannot reach it.
    const auto end = (reinterpret_cast<std::uintptr_t>(data) & 0x1fffffff) + bytes;
    if (data && end > kMediaEngineReach && !warnedHigh_) {
        warnedHigh_ = true;
        char line[160];
        std::snprintf(line, sizeof(line),
                      "audio: the Media Engine is given %u bytes at %08x, past %08x (its "
                      "documented reach)\n",
                      static_cast<unsigned>(bytes),
                      static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(data)),
                      static_cast<unsigned>(kMediaEngineReach));
        log(line);
    }
}

void PspAudio::publishAll()
{
    if (!mainCpuMixing_)
        sceKernelDcacheWritebackAll();
}

// The renderer's side: on the Media Engine, its cache's lines (whole lines:
// the range widened to them); on the main CPU (-nomediaengine) the game's
// cache is its own, and nothing is to be done.
void PspAudio::acquire(const void* data, std::size_t bytes)
{
    if (!data || !bytes || mainCpuMixing_)
        return;
    const auto at = reinterpret_cast<std::uintptr_t>(data);
    const std::uintptr_t first = at & ~std::uintptr_t{63};
    mediaengine::invalidateRange(first, static_cast<std::uint32_t>(at + bytes - first));
}

void PspAudio::acquireAll()
{
    if (!mainCpuMixing_)
        mediaengine::writebackInvalidateAll();
}

void PspAudio::giveBackAll()
{
    if (!mainCpuMixing_)
        mediaengine::writebackInvalidateAll();
}

// The game's side: its lines of what the Media Engine wrote are older than
// memory (it wrote none of them since it handed them over: clean, so
// writing the whole cache back loses nothing of its own).
void PspAudio::receiveAll()
{
    if (!mainCpuMixing_)
        sceKernelDcacheWritebackInvalidateAll();
}

bool PspAudio::start(platform::AudioSource& source, int sampleRate)
{
    // Plain PCM channels run at the hardware rate; resampling is the
    // mixer's job, which keeps per-voice pitch control in one place.
    if (sampleRate != 44100 || running_)
        return false;

    channel_ = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, PSP_AUDIO_SAMPLE_ALIGN(kBlockFrames),
                                 PSP_AUDIO_FORMAT_STEREO);
    if (channel_ < 0)
        return false;

    source_ = &source;
    startedAt_ = sceKernelGetSystemTimeWide();
    mainThread_ = sceKernelGetThreadId();
    sampleRate_ = sampleRate;

    if (useMediaEngine_) {
        const char* error = nullptr;
        if (!mediaengine::start(source, error)) {
            char line[160];
            std::snprintf(line, sizeof(line), "audio: Media Engine unavailable (%s): no audio\n",
                          error);
            log(line);
            sceAudioChRelease(channel_);
            channel_ = -1;
            return false;
        }
        mediaEngineActive_ = true;
        mediaEngineStarted_ = true;
        log("audio: mixing on the Media Engine\n");
    } else {
        mainCpuMixing_ = true;
        log("audio: mixing on the main CPU (-nomediaengine)\n");
    }

    running_ = true;

    thread_ = sceKernelCreateThread("doom_audio", &PspAudio::threadEntry, kThreadPriority,
                                    kThreadStack, PSP_THREAD_ATTR_USER, nullptr);
    if (thread_ < 0) {
        running_ = false;
        sceAudioChRelease(channel_);
        channel_ = -1;
        return false;
    }
    PspAudio* self = this;
    sceKernelStartThread(thread_, sizeof(self), &self);
    return true;
}

void PspAudio::stop()
{
    if (!running_)
        return;
    running_ = false;
    sceKernelWaitThreadEnd(thread_, nullptr);
    sceKernelDeleteThread(thread_);
    thread_ = -1;
    sceAudioChRelease(channel_);
    channel_ = -1;
}

// After the console slept: the Media Engine lost its code (see
// mediaengine::restart). (Its state, the renderer's, was written back to
// memory as it parked: it goes on from there.)
bool PspAudio::restartMediaEngine(int attempt)
{
    const char* error = nullptr;
    const bool ok = mediaengine::restart(error);
    mediaEngineActive_ = ok;
    char line[192];
    if (ok)
        std::snprintf(line, sizeof(line), "audio: the Media Engine restarted after sleep%s\n",
                      attempt > 1 ? " (tried again)" : "");
    else
        std::snprintf(line, sizeof(line),
                      "audio: the Media Engine did not restart after sleep (%s), try %d of %d%s\n",
                      error, attempt, kRestartTries, attempt == kRestartTries ? ": no audio" : "");
    log(line);
    return ok;
}

void PspAudio::stopMediaEngine(const char* reason)
{
    if (!mediaEngineActive_.exchange(false))
        return;
    char state[384];
    mediaengine::describe(state, sizeof(state));
    char line[512];
    std::snprintf(line, sizeof(line), "audio: the Media Engine %s (%s; %u blocks late): no audio\n",
                  reason, state, static_cast<unsigned>(lateBlocks_));
    log(line);
}

void PspAudio::reportLate()
{
    if (lateBlocks_ > 8)
        return; // the first few say enough
    char state[384];
    mediaengine::describe(state, sizeof(state));
    // The game thread now: running, ready (preempted) or waiting, and for
    // what (wait type and object), with its preemption counts.
    SceKernelThreadInfo info{};
    info.size = sizeof(info);
    char thread[160] = "game thread: unknown";
    if (sceKernelReferThreadStatus(mainThread_, &info) >= 0)
        std::snprintf(thread, sizeof(thread),
                      "game thread: status %d, priority %d, wait type %d on %08x, preempted %u "
                      "by threads, %u by interrupts",
                      info.status, info.currentPriority, info.waitType,
                      static_cast<unsigned>(info.waitId),
                      static_cast<unsigned>(info.threadPreemptCount),
                      static_cast<unsigned>(info.intrPreemptCount));
    char line[640];
    std::snprintf(line, sizeof(line), "audio: block late at %.2f s: %s; %s\n",
                  static_cast<double>(sceKernelGetSystemTimeWide() - startedAt_) / 1e6, state,
                  thread);
    log(line);
}

void PspAudio::renderLocally(std::int16_t* block)
{
    const std::uint64_t start = sceKernelGetSystemTimeWide();
    source_->render(block, kBlockFrames);
    busyMicros_ += static_cast<std::uint32_t>(sceKernelGetSystemTimeWide() - start);
}

int PspAudio::threadEntry(SceSize /*args*/, void* argp)
{
    (*static_cast<PspAudio**>(argp))->threadLoop();
    sceKernelExitThread(0);
    return 0;
}

void PspAudio::threadLoop()
{
    // The hardware plays straight from our buffer, and the output call
    // returns once the block before has finished: only then may that
    // buffer be rewritten. The Media Engine keeps two blocks rendered (or
    // under way) ahead of the one playing, in buffers of their own
    // (mediaengine::kBuffers): a block may take two blocks' time.
    int current = 0;                                 // (the main CPU's own two, -nomediaengine)
    std::uint32_t played = mediaengine::requested(); // the last block handed to the hardware
    int blocks = 0;
    unsigned resumes = PspSystem::resumeGeneration();
    unsigned suspends = PspSystem::suspendGeneration();
    bool parked = false; // (the Media Engine, for a sleep)
    bool parkAnswered = false;
    std::uint64_t parkedAt = 0;
    while (running_) {
        // The console is going to sleep: the Media Engine parked first,
        // between blocks (see mediaengine::park), silence meanwhile.
        if (suspends != PspSystem::suspendGeneration()) {
            suspends = PspSystem::suspendGeneration();
            if (mediaEngineActive_ && !parked) {
                mediaengine::waitDone(2 * kMediaEngineBlockWaitMicros); // (those asked for)
                parkAnswered = mediaengine::park(kParkWaitMicros);
                parked = true;
                parkedAt = sceKernelGetSystemTimeWide();
            }
        }
        // Awake again (or no sleep came after all): it starts afresh.
        const bool parkedTooLong =
            parked && sceKernelGetSystemTimeWide() - parkedAt > kParkedMostMicros;
        if (resumes != PspSystem::resumeGeneration() || parkedTooLong) {
            resumes = PspSystem::resumeGeneration();
            if (parked)
                log(parkAnswered ? "audio: the Media Engine was parked for the sleep\n"
                                 : "audio: the Media Engine did not park before the sleep\n");
            parked = false;
            // (Now and then, after a sleep, it does not answer, though a
            // restart takes 2 ms: reset again, a little later.)
            bool restarted = false;
            for (int attempt = 1; mediaEngineStarted_ && !restarted && attempt <= kRestartTries;
                 ++attempt) {
                if (attempt > 1)
                    sceKernelDelayThread(kRestartRetryMicros);
                restarted = restartMediaEngine(attempt);
            }
            // (Nothing is under way after a restart: it starts afresh.)
            played = mediaengine::requested();
        }
        if (parked) {
            sceAudioOutputPannedBlocking(channel_, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX,
                                         g_silence);
            continue;
        }
        if (mainCpuMixing_) {
            renderLocally(g_blocks[current]);
            sceAudioOutputPannedBlocking(channel_, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX,
                                         g_blocks[current]);
            current ^= 1;
            continue;
        }
        if (!mediaEngineActive_) { // (taken for dead: no audio)
            sceAudioOutputPannedBlocking(channel_, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX,
                                         g_silence);
            continue;
        }
        // Two blocks asked for ahead of the one playing.
        while (mediaengine::requested() - played <
               static_cast<std::uint32_t>(mediaengine::kBuffers - 1))
            mediaengine::request();
        const std::uint32_t next = played + 1;
        const bool delivered = mediaengine::waitFor(next, kMediaEngineBlockWaitMicros);
        if (!delivered) {
            ++lateBlocks_; // silence now; the same block is waited for again
            reportLate();
            sceAudioOutputPannedBlocking(channel_, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX,
                                         g_silence);
            continue;
        }
        sceAudioOutputPannedBlocking(channel_, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX,
                                     mediaengine::buffer(next));
        played = next;
        // Once, ~12 s in: how the Media Engine idles (its timer wakes it
        // about once a millisecond) and how often it was late.
        if (++blocks == 1000) {
            char state[384];
            mediaengine::describe(state, sizeof(state));
            char line[640];
            std::snprintf(line, sizeof(line),
                          "audio: Media Engine after 1000 blocks: %s; %u late\n", state,
                          static_cast<unsigned>(lateBlocks_));
            log(line);
        }
        // Every 5000 blocks (about a minute): how long a block takes it
        // to render, of the 11.6 ms it has.
        if (blocks % 5000 == 0) {
            mediaengine::RenderStats stats;
            if (mediaengine::renderStats(stats)) {
                char line[240];
                std::snprintf(line, sizeof(line),
                              "audio: the Media Engine renders a block (11.6 ms) in %u us on "
                              "average, %u us at most (music on %s, %u notes; %u sounds; "
                              "commands %#x: bit n, engine::audio::AudioOp n)\n",
                              static_cast<unsigned>(stats.averageMicros),
                              static_cast<unsigned>(stats.maxMicros), stats.maxSynth,
                              static_cast<unsigned>(stats.maxVoices),
                              static_cast<unsigned>(stats.maxSounds),
                              static_cast<unsigned>(stats.maxOps));
                log(line);
                std::snprintf(line, sizeof(line),
                              "audio: by synthesizer: none %u us (%u blocks), OPL2 %u us (%u), "
                              "OPL3 %u us (%u), SoundFont %u us (%u)\n",
                              static_cast<unsigned>(stats.synthMicros[0]),
                              static_cast<unsigned>(stats.synthBlocks[0]),
                              static_cast<unsigned>(stats.synthMicros[1]),
                              static_cast<unsigned>(stats.synthBlocks[1]),
                              static_cast<unsigned>(stats.synthMicros[2]),
                              static_cast<unsigned>(stats.synthBlocks[2]),
                              static_cast<unsigned>(stats.synthMicros[3]),
                              static_cast<unsigned>(stats.synthBlocks[3]));
                log(line);
            }
        }
    }
}

} // namespace psp
