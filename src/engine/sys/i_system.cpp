// SPDX-License-Identifier: GPL-2.0-or-later
//
// System interface implemented over the platform services.
//
#include "sys/i_system.h"
#include "core/per_game.h"
#include "game/g_demo.h"

#include "game/d_net.h"
#include "core/doomdef.h"
#include "core/m_fixed.h"
#include "game/g_game.h"
#include "sys/i_input.h"
#include "sys/i_net.h"
#include "sys/i_sound.h"
#include "sys/i_video.h"
#include "game/m_misc.h"

#include "platform/Platform.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace engine {


// File-private functions used before their definition.

namespace {

ticcmd_t g_emptyCmd;
bool g_inError = false;

} // namespace

ticcmd_t* I_BaseTiccmd()
{
    return &g_emptyCmd;
}

byte* I_ZoneBase(int* size)
{
    std::size_t bytes = 0;
    // (The largest free block before: less than the memory free when it is
    // split, as by something left in the middle of it.)
    const std::size_t largest = platform::system().largestHeapBlock();
    const std::size_t used = platform::system().heapInUse();
    void* block = platform::system().allocateZone(bytes);
    if (!block)
        I_Error("I_ZoneBase: not enough memory for the zone");
    *size = static_cast<int>(bytes);
    I_Printf(
        "I_ZoneBase: %d KiB zone (the largest free block was %u KiB, %u KiB of the heap in use)\n",
        *size / 1024, static_cast<unsigned>(largest / 1024), static_cast<unsigned>(used / 1024));
    return static_cast<byte*>(block);
}

namespace {
// Microseconds since the first call, times TICRATE.
std::uint64_t ticMicros()
{
    static std::uint64_t base = 0;
    PER_GAME(base);
    const std::uint64_t now = platform::system().microseconds();
    if (base == 0)
        base = now;
    return (now - base) * TICRATE;
}
} // namespace

int I_GetTime()
{
    return static_cast<int>(ticMicros() / 1000000u);
}

std::int64_t I_GetTimeFixed()
{
    const std::uint64_t t = ticMicros();
    return static_cast<std::int64_t>((t / 1000000u) << FRACBITS) +
           static_cast<std::int64_t>(((t % 1000000u) << FRACBITS) / 1000000u);
}

void I_Yield()
{
    // Roughly a quarter of a tic; keeps latency low without spinning.
    platform::system().sleepMicroseconds(1000);
}

void I_Init()
{
    I_InitInput();
    I_InitSound();
}

void I_StartFrame() {}

void I_StartTic()
{
    if (platform::system().quitRequested())
        I_Quit();
    I_PollInput();
}

void I_Quit()
{
    G_FinishRecording();
    D_QuitNetGame();
    I_ShutdownNetwork();
    I_ShutdownSound();
    I_ShutdownMusic();
    M_SaveDefaults();
    I_ShutdownGraphics();
    platform::system().exit();
    __builtin_unreachable();
}

void I_WaitVBL(int count)
{
    platform::system().sleepMicroseconds(static_cast<std::uint32_t>(count) * (1000000u / 70u));
}

byte* I_AllocLow(int length)
{
    // Aligned new (C++17): portable (the screens', I_FreeLow when they grow).
    void* mem =
        ::operator new(static_cast<std::size_t>(length), std::align_val_t{64}, std::nothrow);
    if (!mem)
        I_Error("I_AllocLow: failed to allocate %d bytes", length);
    std::memset(mem, 0, static_cast<std::size_t>(length));
    return static_cast<byte*>(mem);
}

void I_FreeLow(byte* block)
{
    ::operator delete(block, std::align_val_t{64});
}

void I_Tactile(int /*on*/, int /*off*/, int /*total*/)
{
    // The PSP has no rumble.
}

void I_FlushLog()
{
    platform::system().flushLog();
}

void I_Printf(const char* fmt, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    platform::system().log(buffer);
}


void I_Error(const char* error, ...)
{
    char message[512];
    va_list args;
    va_start(args, error);
    std::vsnprintf(message, sizeof(message), error, args);
    va_end(args);

    // Errors raised while shutting down must not recurse.
    if (!g_inError) {
        g_inError = true;
        if (G_DemoRecording())
            G_CheckDemoStatus();
        D_QuitNetGame();
        I_ShutdownSound();
    }

    char full[600];
    std::snprintf(full, sizeof(full), "Error: %s\n", message);
    platform::system().fatalError(full);
    __builtin_unreachable();
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_emptyCmd, g_inError);

} // namespace engine
