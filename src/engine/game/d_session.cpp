// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_session.h"

#include "core/m_argv.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "game/d_cache.h"
#include "game/d_main.h"
#include "platform/Platform.h"
#include "sys/i_busy.h"
#include "sys/i_sound.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace engine {

namespace {

// Thrown by D_ToLauncher, caught by D_PlayGames.
struct GameLeft
{};

// The first game's zone: what the next ones are to find room for too.
std::size_t g_zoneWanted = 0;
// Beside the zone, as PspSystem::allocateZone keeps free (less a little:
// the launcher was in memory when the first zone was sized).
constexpr std::size_t kBesideZone = 2 * 1024 * 1024;

// Everything a game holds is let go: what runs beside it stopped first,
// then its variables as the program started them, then its memory.
void D_UnloadGame()
{
    auto& system = platform::system();
    const std::uint64_t start = system.microseconds();
    const std::size_t zone = Z_ZoneSize();
    g_zoneWanted = std::max(g_zoneWanted, zone);
    I_BusyStop();
    DC_FinishWrites(); // (a level's cache still being written from its memory)
    system.finishBackground();
    I_UnloadSounds();
    PerGame::resetAll();
    Z_Shutdown();
    const std::size_t largest = system.largestHeapBlock(); // (0: not known)
    I_Printf("game left: %d variables as at the start, in %d ms; the zone was %zu KiB, the largest "
             "free block is %zu KiB\n",
             PerGame::count(), static_cast<int>((system.microseconds() - start) / 1000),
             zone / 1024, largest / 1024);
    system.flushLog();
    if (largest != 0 && largest < g_zoneWanted + kBesideZone) {
        I_Printf("game left: not room enough for the next one's zone: the program starts again\n");
        system.restart();
    }
}

} // namespace

void D_ToLauncher()
{
    // -relaunch: the program started again, as before 1.3 (a way round, if
    // a game should ever leave something behind).
    if (M_CheckParm("-relaunch"))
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
