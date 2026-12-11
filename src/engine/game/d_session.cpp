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

#include <cstdint>
#include <exception>

namespace engine {

namespace {

// Thrown by D_ToLauncher, caught by D_PlayGames.
struct GameLeft final : std::exception
{
    const char* what() const noexcept override { return "the game is left (D_ToLauncher)"; }
};

// Everything a game holds is let go: what runs beside it stopped first,
// then its variables as the program started them, then its memory.
void D_UnloadGame()
{
    auto& system = platform::system();
    const std::uint64_t start = system.microseconds();
    I_BusyStop();
    const std::uint64_t stopped = system.microseconds();
    DC_FinishWrites(); // (a level's cache still being written from its memory)
    system.finishBackground();
    I_UnloadSounds();
    PerGame::resetAll();
    Z_Shutdown();
    I_Printf("game left: %d variables as at the start, in %d ms (after %d ms of melting); the "
             "largest free block %zu KiB\n",
             PerGame::count(), static_cast<int>((system.microseconds() - stopped) / 1000),
             static_cast<int>((stopped - start) / 1000), system.largestHeapBlock() / 1024);
    system.flushLog();
}

} // namespace

void D_ToLauncher()
{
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
