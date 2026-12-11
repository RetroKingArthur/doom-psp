// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_session.h"

#include "core/m_argv.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "game/d_cache.h"
#include "game/d_main.h"
#include "platform/Platform.h"
#include "sys/i_busy.h"
#include "sys/i_net.h"
#include "sys/i_sound.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>

namespace engine {

namespace {

// Thrown by D_ToLauncher, caught by D_PlayGames.
struct GameLeft final : std::exception
{
    const char* what() const noexcept override { return "the game is left (D_ToLauncher)"; }
};

// The biggest zone a game has had: what the next ones are to have room for.
std::size_t g_zoneWanted = 0;

// Whether the next game would get a zone as big (or nearly: a little of the
// memory may be left in pieces).
bool roomForAnother()
{
    auto& system = platform::system();
    std::size_t size = 0;
    if (void* zone = system.allocateZone(size))
        system.freeZone(zone);
    I_Printf("game left: the next one's zone would be %zu KiB (it was %zu)\n", size / 1024,
             g_zoneWanted / 1024);
    return size + g_zoneWanted / 32 >= g_zoneWanted;
}

// Everything a game holds is let go: what runs beside it stopped first,
// then its variables as the program started them, then its memory.
void D_UnloadGame()
{
    auto& system = platform::system();
    const std::uint64_t start = system.microseconds();
    I_BusyStop();
    const std::uint64_t stopped = system.microseconds();
    g_zoneWanted = std::max(g_zoneWanted, static_cast<std::size_t>(Z_ZoneSize()));
    DC_FinishWrites(); // (a level's cache still being written from its memory)
    system.finishBackground();
    I_UnloadSounds();
    PerGame::resetAll();
    Z_Shutdown();
    I_Printf("game left: %d variables as at the start, in %d ms (after %d ms of melting)\n",
             PerGame::count(), static_cast<int>((system.microseconds() - stopped) / 1000),
             static_cast<int>((stopped - start) / 1000));
    if (!roomForAnother()) {
        I_Printf("game left: too little: the program starts again\n");
        system.restart();
    }
    system.flushLog();
}

} // namespace

void D_ToLauncher()
{
    // The program started again instead, as every game once did: after one
    // over the network (the PSP's Wi-Fi taken down and up again within one
    // program is not proven on a real one); -relaunch, always (a way round,
    // should a game ever leave something behind).
    if (I_NetworkUsed() || M_CheckParm("-relaunch"))
        platform::system().restart();
    throw GameLeft{};
}

void D_PlayGames(int argc, char** argv, NextArguments nextArguments)
{
    for (;;) {
        M_SetArgs(argc, argv);
        try {
            D_DoomMain();
        } catch (const GameLeft&) {
            D_UnloadGame();
        }
        if (nextArguments && !nextArguments(argc, argv))
            platform::system().exit();
    }
}

} // namespace engine
