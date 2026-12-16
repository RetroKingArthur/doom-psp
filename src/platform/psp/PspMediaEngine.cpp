// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspMediaEngine.h"

#include <pspkernel.h>
#include <psputils.h>

// third_party/psp-me-core (MIT, mcidclan). me-core.h defines the Media
// Engine's start-up handler, so it is included in this file only.
#include <me-core.h>
#include <kernel/kcall.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace psp::mediaengine {

namespace {

// Control block shared with the Media Engine. Only ever accessed through
// its uncached alias, so neither CPU's cache holds a copy of it -- provided
// nothing else shares its cache lines: hence whole lines (alignas on the
// type pads its size too). With 36 bytes, the linker put the 3D renderer's
// and the platform's variables in the rest of its line; their writes left
// that line dirty in the main CPU's cache with an old copy of the block,
// and each cache flush wrote the old request and done counters back over
// the live ones (the Media Engine "stopped" at level loads, when textures
// are swizzled, on hardware).
struct alignas(64) Shared
{
    std::uint32_t requestSeq; // bumped by the main CPU for each block
    std::uint32_t requestBuffer;
    std::uint32_t doneSeq; // set by the Media Engine when a block is done
    std::uint32_t alive;   // set once the Media Engine's loop runs
    std::uint32_t gp;      // the main CPU's $gp, for the engine code it runs
    platform::AudioSource* source;
    // Diagnostics, for the log when the main CPU gives up on it.
    std::uint32_t stage;  // 0 waiting, 1 locking, 2 rendering, 3 copying, 4 syncing
    std::uint32_t blocks; // blocks delivered
    std::uint32_t wakes;  // times the Media Engine woke from a halt
    // The lock on the source's state (Peterson's, see enter()): each CPU's
    // wish to hold it, and whose turn it is to wait.
    std::uint32_t want[2]; // [kMainCpu], [kMediaEngine]
    std::uint32_t turn;
    // Before a sleep (park): asked by the main CPU; set by the Media
    // Engine once it has stopped between blocks, touching no memory.
    std::uint32_t park;
    std::uint32_t parked;
    // How long render() takes, in the Media Engine's CP0 Count ticks (half
    // its clock: 166.5 per microsecond at 333 MHz), since renderStats().
    std::uint32_t renderTicks;
    std::uint32_t renderMaxTicks;
    std::uint32_t renderBlocks;
    // What the longest of them played (platform::kTraceSynth, Voices, Sounds).
    std::uint32_t renderMaxSynth;
    std::uint32_t renderMaxVoices;
    std::uint32_t renderMaxSounds;
};

static_assert(sizeof(Shared) % 64 == 0, "the control block must fill whole cache lines");
Shared g_shared;
// platform::audioTrace's slots (where the render is), read uncached.
alignas(64) std::uint32_t g_trace[16];
static_assert(sizeof(g_trace) % 64 == 0, "whole cache lines (see Shared)");
alignas(64) std::int16_t g_out[2][kBlockFrames * 2];
// The Media Engine's own render buffer (cached; the main CPU never touches it).
alignas(64) std::int16_t g_scratch[kBlockFrames * 2];

std::uint32_t g_requested = 0;

template <typename T>
T* uncached(T* p)
{
    return reinterpret_cast<T*>(reinterpret_cast<std::uintptr_t>(p) | UNCACHED_USER_MASK);
}

volatile Shared* shared()
{
    return uncached(static_cast<volatile Shared*>(&g_shared));
}

} // namespace
} // namespace psp::mediaengine

namespace psp::mediaengine {
namespace {

// The lock on the source's state, between the two CPUs: Peterson's
// algorithm on the uncached control block, so plain code on either CPU.
// (The hardware mutex at 0xbc100048 needs kernel mode on the main CPU: a
// call through the custom firmware's kernel bridge each time, ~125 us, for
// every sound started or changed.) Each step is a sync apart, so each CPU
// sees the other's writes in order.
constexpr int kMainCpu = 0;
constexpr int kMediaEngine = 1;

// One attempt: true if `self` now holds the lock; false (its wish withdrawn)
// while the other holds it, or wants it and it is ours to wait.
bool tryEnter(volatile Shared* s, int self)
{
    const int other = self ^ 1;
    s->want[self] = 1;
    meLibSync();
    s->turn = static_cast<std::uint32_t>(other);
    meLibSync();
    if (s->want[other] != 0 && s->turn == static_cast<std::uint32_t>(other)) {
        s->want[self] = 0;
        meLibSync();
        return false;
    }
    return true;
}

void leave(volatile Shared* s, int self)
{
    meLibSync(); // everything written while holding it, first
    s->want[self] = 0;
    meLibSync();
}

} // namespace
} // namespace psp::mediaengine

// The Media Engine's exceptions (faults, not interrupts), for the log:
// cause, address of the faulting instruction, count, bad address. Written
// through the uncached alias, so the main CPU sees them even if the Media
// Engine never gets past the fault. Our definition replaces psp-me-core's
// empty (weak) one; its exception handler calls it on every exception with
// only $k0, $k1, $at and $ra saved, hence plain assembly using $k0/$k1.
extern "C" {
alignas(64) volatile std::uint32_t g_meException[16];
}
static_assert(sizeof(g_meException) % 64 == 0, "whole cache lines (see Shared)");
asm(R"(
    .text
    .globl meLibOnException
    .type meLibOnException, @function
    .set push
    .set noreorder
    .set noat
meLibOnException:
    mfc0  $k0, $13
    andi  $k0, $k0, 0x7c
    beqz  $k0, 1f
    nop
    lui   $k1, %hi(g_meException)
    addiu $k1, $k1, %lo(g_meException)
    lui   $k0, 0x4000
    or    $k1, $k1, $k0
    mfc0  $k0, $13
    sw    $k0, 0($k1)
    mfc0  $k0, $14
    sw    $k0, 4($k1)
    mfc0  $k0, $8
    sw    $k0, 12($k1)
    lw    $k0, 8($k1)
    addiu $k0, $k0, 1
    sw    $k0, 8($k1)
    sync
1:
    jr    $ra
    nop
    .set pop
    .size meLibOnException, .-meLibOnException
)");

namespace psp::mediaengine {

namespace {

// The Media Engine's interrupts are only ever taken while it is about to
// halt or halted. psp-me-core's handler "replays" an interrupted branch by
// stepping the return address back one instruction when the interrupt hit a
// delay slot, which on this CPU re-runs the instruction before the branch:
// harmless here (a reload), but an interrupt landing in the mixing code
// corrupted it (a wake-up from the main CPU that raced the Media Engine
// waking left it stuck mid-block). Its timer's interrupt comes due at any
// time; it then waits, pending, until interrupts are switched on below.
__attribute__((noinline)) void interruptsOff()
{
    asm volatile(".set push\n"
                 ".set noreorder\n"
                 "mfc0  $8, $12\n"
                 "li    $9, -2\n" // all but IE
                 "and   $8, $8, $9\n"
                 "mtc0  $8, $12\n"
                 "sync\n"
                 ".set pop\n"
                 :
                 :
                 : "$8", "$9", "memory");
}

// Interrupts on (a pending one is taken at once), halt unless a request has
// arrived meanwhile, interrupts off again. Every instruction an interrupt
// can land on here is safe to run twice.
// The CP0 Count register: it runs at half the CPU's clock and wraps (so
// only differences mean anything).
inline std::uint32_t countRegister()
{
    std::uint32_t count;
    asm volatile("mfc0 %0, $9" : "=r"(count));
    return count;
}

__attribute__((noinline)) void haltUntilRequest(volatile std::uint32_t* requestSeq,
                                                std::uint32_t done)
{
    asm volatile(".set push\n"
                 ".set noreorder\n"
                 "mfc0  $8, $12\n"
                 "ori   $8, $8, 1\n" // IE
                 "mtc0  $8, $12\n"
                 "sync\n"
                 "lw    $9, 0(%0)\n"
                 "bne   $9, %1, 1f\n"
                 "nop\n"
                 ".word 0x70000000\n" // halt (meLibHalt)
                 "nop\n"
                 "1:\n"
                 ".set pop\n"
                 :
                 : "r"(requestSeq), "r"(done)
                 : "$8", "$9", "memory");
    interruptsOff();
}

// The Media Engine's loop: render each requested block. Runs with the main
// CPU's $gp (set by meLibOnProcess), so the engine's globals resolve as they
// do on the main CPU.
//
// Between blocks it halts (the pipeline stops, saving power and the bus
// bandwidth polling would use), woken by its own timer every millisecond
// (psp-me-core's: compare = count + 166500, 1 ms at 333 MHz) to look for a
// request. So the main CPU never has to wake it: waking it is a system
// register write, kernel mode, and through the custom firmware's kernel
// bridge each one flushes the whole CPU cache (~90 a second crashed the
// game). A block starts at most a millisecond late; each lasts 11.6 ms.
__attribute__((noinline)) void renderLoop()
{
    volatile Shared* s = shared();
    std::uint32_t done = s->doneSeq;
    meLibExceptionHandlerInit(1); // its timer, every millisecond
    interruptsOff();
    s->want[kMediaEngine] = 0; // (a start after a reset: not holding it)
    s->alive = 1;
    meLibSync();
    for (;;) {
        if (s->park) {
            // The console is about to sleep, and the sleep holds this CPU
            // in reset wherever it is: switched off in the middle of a
            // block (its reads and writes of main memory), the console
            // could not wake again. Here, between blocks, it waits for the
            // reset doing nothing (no timer, no memory: the loop is in its
            // instruction cache).
            s->parked = 1;
            meLibSync();
            interruptsOff();
            for (;;)
                meLibDelayPipeline();
        }
        const std::uint32_t seq = s->requestSeq;
        if (seq == done) {
            haltUntilRequest(&s->requestSeq, done);
            s->wakes = s->wakes + 1;
            continue;
        }
        s->stage = 1;
        while (!tryEnter(s, kMediaEngine)) {
            // Back off longer than one attempt so the main CPU can get in.
            for (int i = 0; i < 64; ++i)
                meLibDelayPipeline();
        }
        s->stage = 4;
        meLibDcacheWritebackInvalidateAll(); // see the main CPU's latest state
        s->stage = 2;
        const std::uint32_t start = countRegister();
        s->source->render(g_scratch, kBlockFrames);
        const std::uint32_t ticks = countRegister() - start;
        s->renderTicks = s->renderTicks + ticks;
        s->renderBlocks = s->renderBlocks + 1;
        if (ticks > s->renderMaxTicks) {
            s->renderMaxTicks = ticks;
            const volatile std::uint32_t* t = uncached(&g_trace[0]);
            s->renderMaxSynth = t[platform::kTraceSynth];
            s->renderMaxVoices = t[platform::kTraceVoices];
            s->renderMaxSounds = t[platform::kTraceSounds];
        }
        meLibDcacheWritebackInvalidateAll(); // publish ours
        leave(s, kMediaEngine);
        s->stage = 3;

        auto* out = uncached(reinterpret_cast<volatile std::uint32_t*>(g_out[s->requestBuffer]));
        const auto* in = reinterpret_cast<const std::uint32_t*>(g_scratch);
        for (int i = 0; i < kBlockFrames; ++i) // one stereo frame per word
            out[i] = in[i];
        meLibSync();
        s->blocks = s->blocks + 1;
        s->stage = 0;
        s->doneSeq = seq;
        done = seq;
    }
}

} // namespace

bool start(platform::AudioSource& source, const char*& error)
{
    // The shared areas were zeroed through the cache at start-up: push
    // those lines out before using the uncached aliases.
    sceKernelDcacheWritebackInvalidateAll();
    volatile Shared* s = shared();
    s->requestSeq = 0;
    s->requestBuffer = 0;
    s->doneSeq = 0;
    s->alive = 0;
    s->source = &source;
    s->stage = 0;
    s->blocks = 0;
    s->wakes = 0;
    s->park = 0;
    s->parked = 0;
    s->renderTicks = 0;
    s->renderMaxTicks = 0;
    s->renderBlocks = 0;
    s->renderMaxSynth = 0;
    s->renderMaxVoices = 0;
    s->renderMaxSounds = 0;
    for (int i = 0; i < 16; ++i) {
        uncached(&g_meException[0])[i] = 0;
        uncached(&g_trace[0])[i] = 0;
    }
    platform::audioTrace = uncached(static_cast<volatile std::uint32_t*>(&g_trace[0]));
    std::uint32_t gp;
    asm volatile("move %0, $gp" : "=r"(gp));
    s->gp = gp;
    g_requested = 0;

    const int result = meLibDefaultInit();
    if (result < 0) {
        // (Its kernel calls go through the custom firmware's kernel bridge,
        // KernelCall.c: -1 when there is none.)
        switch (result) {
        case ERROR_ON_KINIT:
            error = "could not hook the system events (needs ARK-4, ARK-5 or PRO custom firmware)";
            break;
        case -1:
            error = "no kernel bridge (needs ARK-4, ARK-5 or PRO custom firmware)";
            break;
        case ERROR_ON_ME_IMG:
            error = "this PSP model's Media Engine image is not supported";
            break;
        default:
            error = "start-up failed";
        }
        return false;
    }
    for (int waited = 0; waited < 500; ++waited) {
        if (s->alive)
            return true;
        sceKernelDelayThread(1000);
    }
    error = "it did not respond";
    return false;
}

namespace {

// In kernel mode (through the kernel bridge): meLibReset copies the Media
// Engine's code back to its own memory and lets it out of reset.
int resetInKernel()
{
    meLibReset();
    return 0;
}

} // namespace

bool restart(const char*& error)
{
    volatile Shared* s = shared();
    // Held in reset since the console slept: whatever it was doing is gone,
    // the lock included (it may have held it when it stopped).
    s->alive = 0;
    s->park = 0;
    s->parked = 0;
    s->want[kMediaEngine] = 0;
    s->requestSeq = g_requested;
    s->doneSeq = g_requested;
    s->stage = 0;
    meLibSync();
    if (kcall(resetInKernel, 0) < 0) {
        error = "the kernel bridge refused";
        return false;
    }
    for (int waited = 0; waited < 500; ++waited) {
        if (s->alive)
            return true;
        sceKernelDelayThread(1000);
    }
    error = "it did not respond";
    return false;
}

bool park(std::uint32_t timeoutMicros)
{
    volatile Shared* s = shared();
    s->park = 1;
    meLibSync();
    s->requestSeq = ++g_requested; // (wakes it from its halt to see it)
    const std::uint64_t start = sceKernelGetSystemTimeWide();
    while (!s->parked) {
        if (sceKernelGetSystemTimeWide() - start > timeoutMicros)
            return false;
        sceKernelDelayThread(100);
    }
    return true;
}

void request(int index)
{
    volatile Shared* s = shared();
    s->requestBuffer = static_cast<std::uint32_t>(index);
    meLibSync();
    s->requestSeq = ++g_requested; // its timer wakes it to see this
}

bool waitDone(std::uint32_t timeoutMicros)
{
    volatile Shared* s = shared();
    const std::uint64_t start = sceKernelGetSystemTimeWide();
    while (s->doneSeq != g_requested) {
        if (sceKernelGetSystemTimeWide() - start > timeoutMicros)
            return false;
        sceKernelDelayThread(100);
    }
    return true;
}

std::int16_t* buffer(int index)
{
    return uncached(g_out[index]);
}

bool tryLock()
{
    return tryEnter(shared(), kMainCpu);
}

void unlock()
{
    leave(shared(), kMainCpu);
}

namespace {
const char* musicSynthName(std::uint32_t traced)
{
    static const char* const kNames[] = {"nothing", "OPL2", "OPL3", "a SoundFont"};
    return traced < 4 ? kNames[traced] : "?";
}
} // namespace

bool renderStats(RenderStats& stats)
{
    constexpr std::uint32_t kTicksPerMicro = 166; // 166.5 at 333 MHz
    volatile Shared* s = shared();
    const std::uint32_t blocks = s->renderBlocks;
    if (blocks == 0)
        return false;
    stats.averageMicros = s->renderTicks / blocks / kTicksPerMicro;
    stats.maxMicros = s->renderMaxTicks / kTicksPerMicro;
    stats.maxSynth = musicSynthName(s->renderMaxSynth);
    stats.maxVoices = s->renderMaxVoices;
    stats.maxSounds = s->renderMaxSounds;
    // (Racing the Media Engine: a block counted now may be lost. These
    // are for the log.)
    s->renderTicks = 0;
    s->renderMaxTicks = 0;
    s->renderBlocks = 0;
    s->renderMaxSynth = 0;
    s->renderMaxVoices = 0;
    s->renderMaxSounds = 0;
    return true;
}

void describe(char* text, std::size_t size)
{
    static const char* const kStages[] = {"waiting", "locking", "rendering", "copying", "syncing"};
    volatile Shared* s = shared();
    const std::uint32_t stage = s->stage;
    const int n = std::snprintf(text, size, "%s, %u blocks delivered, request %u done %u, %u wakes",
                                stage < 5 ? kStages[stage] : "?", static_cast<unsigned>(s->blocks),
                                static_cast<unsigned>(s->requestSeq),
                                static_cast<unsigned>(s->doneSeq), static_cast<unsigned>(s->wakes));
    const volatile std::uint32_t* t = uncached(&g_trace[0]);
    std::size_t used = n > 0 ? static_cast<std::size_t>(n) : 0;
    if (used < size)
        used += static_cast<std::size_t>(
            std::max(0, std::snprintf(text + used, size - used,
                                      "; render step %u (cursor %u of %u, clock %u, %u loops); "
                                      "music on %s, %u notes; %u sounds",
                                      static_cast<unsigned>(t[platform::kTraceStep]),
                                      static_cast<unsigned>(t[platform::kTraceCursor]),
                                      static_cast<unsigned>(t[platform::kTraceEvents]),
                                      static_cast<unsigned>(t[platform::kTraceClock]),
                                      static_cast<unsigned>(t[platform::kTraceLoops]),
                                      musicSynthName(t[platform::kTraceSynth]),
                                      static_cast<unsigned>(t[platform::kTraceVoices]),
                                      static_cast<unsigned>(t[platform::kTraceSounds]))));
    const volatile std::uint32_t* e = uncached(&g_meException[0]);
    if (e[2] != 0 && used < size)
        std::snprintf(text + used, size - used,
                      "; %u exceptions, last cause %08x at %08x (address %08x)",
                      static_cast<unsigned>(e[2]), static_cast<unsigned>(e[0]),
                      static_cast<unsigned>(e[1]), static_cast<unsigned>(e[3]));
}

} // namespace psp::mediaengine

// The system's sleep event, in kernel mode on the main CPU (the Media
// Engine's own event handler, which psp-me-core's replaces; see
// KernelCall.c): hold the Media Engine in reset, so it is not left running
// whatever its wiped memory holds when the console wakes. It stays in reset
// until restart() (psp-me-core's own wake hook does nothing). It runs with
// the system's $gp, so it reads no globals of ours: 0x14 is psp-me-core's
// SC_HW_RESET, written as it stands.
extern "C" __attribute__((noinline, aligned(4))) void meLibOnSleep()
{
    HW_SYS_RESET_ENABLE = 0x14;
    meLibSync();
}

// Entry point on the Media Engine (called by psp-me-core's handler).
void meLibOnProcess()
{
    meLibDcacheWritebackInvalidateAll();
    const std::uint32_t gp = psp::mediaengine::shared()->gp;
    asm volatile("move $gp, %0" : : "r"(gp));
    psp::mediaengine::renderLoop();
}
