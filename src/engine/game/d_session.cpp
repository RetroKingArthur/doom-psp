// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_session.h"

#include "core/per_game.h"
#include "core/z_zone.h"
#include "game/d_cache.h"
#include "game/d_main.h"
#include "game/d_net.h"
#include "game/g_demo.h"
#include "game/m_misc.h"
#include "platform/Platform.h"
#include "sys/i_busy.h"
#include "sys/i_net.h"
#include "sys/i_sound.h"
#include "sys/i_video.h"
#include "sys/i_system.h"

#include <cstdint>
#include <exception>

namespace engine {

namespace {

// Thrown by D_LeaveGame, caught by D_PlayGame.
struct GameLeft final : std::exception
{
    const char* what() const noexcept override { return "the game is left (D_LeaveGame)"; }
};

// Everything a game holds is let go: what runs beside it stopped first,
// then its variables as the program started them, then its memory.
void D_UnloadGame()
{
    auto& system = platform::system();
    const std::uint64_t start = system.microseconds();
    I_BusyStop();
    I_SetGameFrame(false); // (the game's last frame melted away)
    const std::uint64_t stopped = system.microseconds();
    DC_FinishWrites(); // (a level's cache still being written from its memory)
    system.finishBackground();
    I_UnloadSounds();
    PerGame::resetAll();
    Z_Shutdown();
    I_Printf("game left: %d variables as at the start, in %d ms (after %d ms of melting); the "
             "largest free block %zu KiB, %zu KiB of the heap in use\n",
             PerGame::count(), static_cast<int>((system.microseconds() - stopped) / 1000),
             static_cast<int>((stopped - start) / 1000), system.largestHeapBlock() / 1024,
             system.heapInUse() / 1024);
    system.flushLog();
}

} // namespace

// A game is being played (D_DoomMain running), and not leaving already.
static bool g_playing = false;

void D_PlayGame(const Launch& launch)
{
    g_playing = true;
    try {
        D_DoomMain(launch);
    } catch (const GameLeft&) {
        g_playing = false;
        D_UnloadGame();
    }
    g_playing = false;
}

void D_OutOfMemory(int bytes)
{
    if (!g_playing)
        return;
    g_playing = false; // (once: what leaving allocates, if anything, ends it)
    I_Printf("D_OutOfMemory: %d bytes wanted, none left: the game is left\n", bytes);
    I_BusyStop(); // (the loading wheel's frames: the dialog has the screen)
    platform::system().showMessage(
        "Not enough memory for this map.\n\nThe game goes back to the launcher. On a "
        "PSP-1000, or with the extra memory switched off, the largest maps may not fit.");
    D_LeaveGame();
}

void D_LeaveGame()
{
    G_FinishRecording();             // (-record: kept, as when quitting)
    I_BusyBegin(BusyLook::MeltAway); // (onto black, while this ends)
    D_QuitNetGame();                 // (the others see this player leave, not fall silent)
    I_ShutdownNetwork();
    M_SaveDefaults();
    throw GameLeft{};
}

} // namespace engine
