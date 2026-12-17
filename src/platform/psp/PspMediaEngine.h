// SPDX-License-Identifier: GPL-2.0-or-later
//
// Producing audio blocks on the Media Engine, the PSP's second CPU.
//
// Started through third_party/psp-me-core, its kernel calls through the
// custom firmware's kernel bridge (KernelCall.c: ARK-4, ARK-5, PRO). The Media Engine then runs a loop that waits for a
// block request, calls AudioSource::render() -- the engine's own mixer and
// synthesizer code, executing on the second CPU -- and copies the result
// to a shared buffer. Requests, completion and buffers live in uncached
// memory; the source's state is guarded by a lock between the two CPUs (in
// that memory too), with each side flushing its data cache around it.
//
#pragma once

#include "../Platform.h"

#include <cstddef>
#include <cstdint>

namespace psp::mediaengine {

constexpr int kBlockFrames = 512;
// Output buffers: one playing, two rendered (or being rendered) ahead of
// it, so a block may take up to two blocks' time (23 ms) without a gap.
constexpr int kBuffers = 3;

// Starts the Media Engine rendering `source`. Returns false (with a reason
// in `error`) if it cannot be started or does not come up.
bool start(platform::AudioSource& source, const char*& error);

// After the console wakes from sleep: the Media Engine's memory (its code)
// is lost in sleep and it is held in reset meanwhile (the system's sleep
// event, see the .cpp), so its code is copied back and it is started again.
// Nothing is pending afterwards. False (with a reason) if it does not come up.
bool restart(const char*& error);

// Before the console sleeps: the Media Engine stops between two blocks and
// waits for the sleep's reset doing nothing (restart() after). False if it
// did not say so within `timeoutMicros`. No request may be pending.
bool park(std::uint32_t timeoutMicros);

// Asks for one more block: block n (numbered from 1 since start or
// restart) goes into buffer n % kBuffers. The Media Engine renders the
// requests in turn, one after another.
void request();
// The last block asked for, and the last rendered.
std::uint32_t requested();
std::uint32_t rendered();
// Waits up to `timeoutMicros` until block `block` is rendered; false on
// time-out (0: only looks).
bool waitFor(std::uint32_t block, std::uint32_t timeoutMicros);

// How long a block took the Media Engine to render since the last call,
// on average and at most (microseconds at 333 MHz), and what the longest
// played; false before the first.
struct RenderStats
{
    std::uint32_t averageMicros = 0;
    std::uint32_t maxMicros = 0;
    const char* maxSynth = "";   // the music's synthesizer: OPL2, OPL3...
    std::uint32_t maxVoices = 0; // its notes sounding
    std::uint32_t maxSounds = 0; // sound effects playing
    std::uint32_t maxOps = 0;    // the commands it took (platform::kTraceOps)
    // By what played the music (none, OPL2, OPL3, a SoundFont): the
    // average (us) and how many blocks.
    std::uint32_t synthMicros[4] = {};
    std::uint32_t synthBlocks[4] = {};
};
bool renderStats(RenderStats& stats);

// Waits up to `timeoutMicros` for the last request; false on time-out.
bool waitDone(std::uint32_t timeoutMicros);

// The output buffer of block `block` (uncached, kBlockFrames stereo frames).
std::int16_t* buffer(std::uint32_t block);

// Cache operations, run ON the Media Engine (the renderer's acquire and
// give-back, platform::Audio): its lines of a range (from a line's start)
// dropped; all of them written back and dropped.
void invalidateRange(std::uintptr_t first, std::uint32_t bytes);
void writebackInvalidateAll();

// Where the Media Engine is (for the log).
void describe(char* text, std::size_t size);

} // namespace psp::mediaengine
