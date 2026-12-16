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
// then is late: silence plays in its place and it is waited for again (it
// may be waiting for the audio lock, which the game holds now and then).
constexpr std::uint32_t kMediaEngineBlockWaitMicros = 15000;
constexpr std::uint32_t kLongHoldMicros = 2000;
// The game cannot wait forever for the shared state: a Media Engine that
// holds it this long is taken for dead, and the audio stays off.
constexpr std::uint64_t kMediaEngineLockTimeoutMicros = 2000000;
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

PspAudio::PspAudio()
{
    mutexCreated_ =
        sceKernelCreateLwMutex(&mutex_, "doom_audio", PSP_LW_MUTEX_ATTR_RECURSIVE, 0, nullptr) == 0;
}

PspAudio::~PspAudio()
{
    stop();
    if (mutexCreated_)
        sceKernelDeleteLwMutex(&mutex_);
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

void PspAudio::lock()
{
    if (mutexCreated_)
        sceKernelLockLwMutex(&mutex_, 1, nullptr);
    if (lockDepth_++ > 0 || !mediaEngineActive_)
        return;
    // Outermost lock while the Media Engine renders: take the lock shared
    // with it, then drop our cached copies so we read what it wrote.
    const std::uint64_t start = sceKernelGetSystemTimeWide();
    while (!mediaengine::tryLock()) {
        if (sceKernelGetSystemTimeWide() - start > kMediaEngineLockTimeoutMicros) {
            stopMediaEngine("held the audio state for 2 s");
            return;
        }
        sceKernelDelayThread(20);
    }
    const std::uint32_t got = sceKernelGetSystemTimeLow();
    const auto waited = static_cast<std::uint32_t>(sceKernelGetSystemTimeWide() - start);
    holdsMeLock_ = true;
    holder_ = reinterpret_cast<std::uint32_t>(__builtin_return_address(0));
    heldSince_ = got | 1; // never 0 while held
    sceKernelDcacheWritebackInvalidateAll();
    // (For the log: how often, how long the game waited for the Media
    // Engine to finish a block, how long the cache took.)
    ++lockCount_;
    lockWaitMicros_ += waited;
    lockWaitMax_ = waited > lockWaitMax_ ? waited : lockWaitMax_;
    flushMicros_ += sceKernelGetSystemTimeLow() - got;
}

void PspAudio::unlock()
{
    if (--lockDepth_ == 0 && holdsMeLock_) {
        // Publish our changes before the Media Engine reads them.
        const std::uint32_t releaseStart = sceKernelGetSystemTimeLow();
        releasing_ = true;
        sceKernelDcacheWritebackInvalidateAll();
        flushMicros_ += sceKernelGetSystemTimeLow() - releaseStart;
        mediaengine::unlock();
        releasing_ = false;
        holdsMeLock_ = false;
        const std::uint32_t now = sceKernelGetSystemTimeLow();
        const std::uint32_t held = now - heldSince_;
        heldSince_ = 0;
        if (held > longestHold_) {
            longestHold_ = held;
            longestHolder_ = holder_;
            longestRelease_ = now - releaseStart;
        }
        if (held > kLongHoldMicros)
            reportLongHold(held, now - releaseStart);
    }
    if (mutexCreated_)
        sceKernelUnlockLwMutex(&mutex_, 1);
}

// After the console slept: the Media Engine lost its code (see
// mediaengine::restart). Under the mutex, so no engine-side lock is in
// progress while it comes back (one waiting on the lost lock gives up
// after kMediaEngineLockTimeoutMicros, then this goes ahead).
bool PspAudio::restartMediaEngine(int attempt)
{
    if (mutexCreated_)
        sceKernelLockLwMutex(&mutex_, 1, nullptr);
    const char* error = nullptr;
    const bool ok = mediaengine::restart(error);
    mediaEngineActive_ = ok;
    if (mutexCreated_)
        sceKernelUnlockLwMutex(&mutex_, 1);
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

// A hold this long can make the Media Engine late (it waits for the lock;
// a block is due every 11.6 ms): say how long and from where.
void PspAudio::reportLongHold(std::uint32_t held, std::uint32_t releasing)
{
    if (++longHolds_ > 8)
        return; // the first few say enough
    char line[160];
    std::snprintf(line, sizeof(line),
                  "audio: main CPU held the lock %u us (%u releasing) from %08x at %.2f s\n",
                  static_cast<unsigned>(held), static_cast<unsigned>(releasing),
                  static_cast<unsigned>(holder_),
                  static_cast<double>(sceKernelGetSystemTimeWide() - startedAt_) / 1e6);
    log(line);
}

void PspAudio::reportLate()
{
    if (lateBlocks_ > 8)
        return; // the first few say enough
    char state[384];
    mediaengine::describe(state, sizeof(state));
    const std::uint32_t since = heldSince_;
    const std::uint32_t holder = holder_;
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
    char mainCpu[448];
    if (since)
        std::snprintf(mainCpu, sizeof(mainCpu),
                      "main CPU holds the lock, for %u us, from %08x%s; %s",
                      static_cast<unsigned>(sceKernelGetSystemTimeLow() - since),
                      static_cast<unsigned>(holder), releasing_ ? ", releasing it" : "", thread);
    else
        std::snprintf(mainCpu, sizeof(mainCpu), "main CPU not holding the lock; %s", thread);
    char line[1152];
    std::snprintf(line, sizeof(line),
                  "audio: block late at %.2f s: %s; %s; longest main-CPU hold so far %u us "
                  "(%u releasing), from %08x\n",
                  static_cast<double>(sceKernelGetSystemTimeWide() - startedAt_) / 1e6, state,
                  mainCpu, static_cast<unsigned>(longestHold_),
                  static_cast<unsigned>(longestRelease_), static_cast<unsigned>(longestHolder_));
    log(line);
}

void PspAudio::renderLocally(std::int16_t* block)
{
    platform::AudioLock guard(*this);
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
    // buffer be rewritten. The Media Engine renders the next block into
    // the other buffer while the current one plays.
    int current = 0;
    bool pending = false;
    int blocks = 0;
    unsigned resumes = PspSystem::resumeGeneration();
    if (mediaEngineActive_) {
        mediaengine::request(0);
        pending = true;
    }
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
                if (pending)
                    mediaengine::waitDone(kMediaEngineBlockWaitMicros);
                parkAnswered = mediaengine::park(kParkWaitMicros);
                parked = true;
                parkedAt = sceKernelGetSystemTimeWide();
                pending = false;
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
            if (restarted) {
                current = 0;
                mediaengine::request(0);
                pending = true;
            } else {
                pending = false;
            }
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
        const bool delivered =
            pending && mediaEngineActive_ && mediaengine::waitDone(kMediaEngineBlockWaitMicros);
        if (pending && mediaEngineActive_ && !delivered) {
            ++lateBlocks_; // silence now; the same block is waited for again
            reportLate();
        }
        sceAudioOutputPannedBlocking(channel_, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX,
                                     delivered ? mediaengine::buffer(current) : g_silence);
        if (!delivered)
            continue;
        // The other buffer has now finished playing.
        mediaengine::request(current ^ 1);
        current ^= 1;
        // Once, ~12 s in: how the Media Engine idles (its timer wakes it
        // about once a millisecond) and how often it was late.
        if (++blocks == 1000) {
            char state[384];
            mediaengine::describe(state, sizeof(state));
            char line[640];
            std::snprintf(
                line, sizeof(line),
                "audio: Media Engine after 1000 blocks: %s; %u late; longest main-CPU "
                "hold %u us (%u releasing), from %08x\n",
                state, static_cast<unsigned>(lateBlocks_), static_cast<unsigned>(longestHold_),
                static_cast<unsigned>(longestRelease_), static_cast<unsigned>(longestHolder_));
            log(line);
        }
        // Every 5000 blocks (about a minute): how long a block takes it
        // to render, of the 11.6 ms it has.
        if (blocks % 5000 == 0) {
            mediaengine::RenderStats stats;
            if (mediaengine::renderStats(stats)) {
                char line[200];
                std::snprintf(line, sizeof(line),
                              "audio: the Media Engine renders a block (11.6 ms) in %u us on "
                              "average, %u us at most (music on %s, %u notes; %u sounds)\n",
                              static_cast<unsigned>(stats.averageMicros),
                              static_cast<unsigned>(stats.maxMicros), stats.maxSynth,
                              static_cast<unsigned>(stats.maxVoices),
                              static_cast<unsigned>(stats.maxSounds));
                log(line);
                // The game's side of it: the audio lock, taken this minute.
                const std::uint32_t count = lockCount_;
                std::snprintf(line, sizeof(line),
                              "audio: the game took the audio lock %u times (%u a second), "
                              "waited %u ms for the Media Engine (%u us at most), its cache "
                              "flushed in %u ms\n",
                              static_cast<unsigned>(count),
                              static_cast<unsigned>(count / 58), // (5000 blocks: 58 s)
                              static_cast<unsigned>(lockWaitMicros_ / 1000),
                              static_cast<unsigned>(lockWaitMax_),
                              static_cast<unsigned>(flushMicros_ / 1000));
                log(line);
                lockCount_ = 0;
                lockWaitMicros_ = 0;
                lockWaitMax_ = 0;
                flushMicros_ = 0;
            }
        }
    }
}

} // namespace psp
