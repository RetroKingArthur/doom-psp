// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspCrash.h"

#include "platform/Platform.h"

#include <pspkernel.h>

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <new>

extern "C" {
extern const char _ftext[]; // the program's code (the linker's)
extern const char _etext[];

// CrashHandler.S: a fault's registers, and how the kernel is given it.
extern std::uint32_t g_crashRegisters[38];
void crashExceptionHandler();
int kexceptionwatch(void (*handler)()); // (KernelCall.c)
[[noreturn]] void crashFault();
}

namespace psp::crash {

namespace {

bool g_crashed = false;
// Given back when memory has run out: the log takes some.
void* g_parachute = nullptr;

bool inCode(std::uint32_t address)
{
    return (address & 3) == 0 && address >= reinterpret_cast<std::uintptr_t>(_ftext) + 8 &&
           address < reinterpret_cast<std::uintptr_t>(_etext);
}

// Whether `address` is where a call returns to (a jal or jalr before it).
bool returnAddress(std::uint32_t address)
{
    if (!inCode(address))
        return false;
    const std::uint32_t call = *reinterpret_cast<const std::uint32_t*>(address - 8);
    return call >> 26 == 3 || (call & 0xfc00003f) == 9;
}

void say(const char* line)
{
    platform::services().system->log(line);
}

// The calls' return addresses from `sp` up: those under way, and some that
// are over (their places not written over since).
void sayStack(std::uint32_t sp)
{
    SceKernelThreadInfo info{};
    info.size = sizeof info;
    if (sceKernelReferThreadStatus(sceKernelGetThreadId(), &info) < 0)
        return;
    const auto bottom = reinterpret_cast<std::uintptr_t>(info.stack);
    const std::uint32_t top = bottom + static_cast<std::uint32_t>(info.stackSize);
    char line[160];
    std::snprintf(line, sizeof line, "crash: thread %s, stack %08x to %08x, sp %08x; calls:\n",
                  info.name, static_cast<unsigned>(bottom), static_cast<unsigned>(top),
                  static_cast<unsigned>(sp));
    say(line);
    if ((sp & 3) != 0 || sp < bottom || sp >= top)
        return;
    int found = 0, length = 0;
    for (std::uint32_t at = sp; at + 4 <= top && found < 48; at += 4) {
        const std::uint32_t value = *reinterpret_cast<const std::uint32_t*>(at);
        if (!returnAddress(value))
            continue;
        length += std::snprintf(line + length, sizeof line - static_cast<std::size_t>(length),
                                " %08x", static_cast<unsigned>(value));
        if (++found % 12 == 0) {
            std::snprintf(line + length, sizeof line - static_cast<std::size_t>(length), "\n");
            say(line);
            length = 0;
        }
    }
    if (length > 0) {
        std::snprintf(line + length, sizeof line - static_cast<std::size_t>(length), "\n");
        say(line);
    }
}

// The first crash is the one told; a crash while telling it just ends.
void begin()
{
    if (g_crashed) {
        sceKernelExitGame();
        sceKernelExitThread(0);
    }
    g_crashed = true;
    std::free(g_parachute);
    g_parachute = nullptr;
}

[[noreturn]] void end(std::uint32_t sp, const char* message)
{
    char line[96];
    std::snprintf(line, sizeof line, "crash: the largest free block %u KiB\n",
                  static_cast<unsigned>(platform::services().system->largestHeapBlock() / 1024));
    sayStack(sp);
    say(line);
    platform::services().system->flushLog(); // (before anything else can go wrong)
    platform::services().system->fatalError(message);
    for (;;) // (it does not come back)
        sceKernelSleepThread();
}

[[noreturn]] void ended(const char* how)
{
    begin();
    char line[192];
    const char* what = "";
    bool memory = false;
    if (const std::exception_ptr error = std::current_exception()) {
        try {
            std::rethrow_exception(error);
        } catch (const std::bad_alloc& e) {
            what = e.what();
            memory = true;
        } catch (const std::exception& e) {
            what = e.what();
        } catch (...) {
            what = "an exception of another type";
        }
    }
    std::snprintf(line, sizeof line, "crash: %s %s\n", how, what);
    say(line);
    end(reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0)),
        memory ? "The PSP's memory ran out. (DOOM.LOG says where.)"
               : "The game stopped on an error. (DOOM.LOG says where.)");
}

} // namespace

void watch()
{
    g_parachute = std::malloc(32 * 1024);
    std::set_terminate([]() { ended("an error not handled:"); });
    std::signal(SIGABRT, [](int) { ended("abort"); });
}

void watchFaults()
{
    static bool asked = false;
    if (asked)
        return;
    asked = true;
    if (kexceptionwatch(crashExceptionHandler) < 0)
        platform::services().system->log("crash: the CPU's faults are not watched\n");
}

} // namespace psp::crash

// Where a faulting thread goes on (CrashHandler.S), as the program again.
extern "C" void crashFault()
{
    using namespace psp::crash;
    begin();
    static const char* const kCauses[] = {"interrupt",
                                          "TLB modification",
                                          "TLB load",
                                          "TLB store",
                                          "address error, reading",
                                          "address error, writing",
                                          "bus error, code",
                                          "bus error, data",
                                          "syscall",
                                          "breakpoint",
                                          "not an instruction",
                                          "coprocessor unusable",
                                          "overflow",
                                          "trap",
                                          "",
                                          "floating point"};
    const std::uint32_t* r = g_crashRegisters;
    const std::uint32_t cause = (r[34] >> 2) & 31;
    char line[192];
    std::snprintf(line, sizeof line, "crash: a fault of the CPU's: %s, at %08x, address %08x\n",
                  cause < 16 ? kCauses[cause] : "?", static_cast<unsigned>(r[32]),
                  static_cast<unsigned>(r[33]));
    say(line);
    for (int i = 0; i < 32; i += 8) {
        std::snprintf(line, sizeof line, "crash: r%-2d %08x %08x %08x %08x %08x %08x %08x %08x\n",
                      i, static_cast<unsigned>(r[i]), static_cast<unsigned>(r[i + 1]),
                      static_cast<unsigned>(r[i + 2]), static_cast<unsigned>(r[i + 3]),
                      static_cast<unsigned>(r[i + 4]), static_cast<unsigned>(r[i + 5]),
                      static_cast<unsigned>(r[i + 6]), static_cast<unsigned>(r[i + 7]));
        say(line);
    }
    end(r[29], "The game crashed. (DOOM.LOG says where.)");
}
