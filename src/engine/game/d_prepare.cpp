// SPDX-License-Identifier: GPL-2.0-or-later
//
// Preparing a game's cache (d_prepare.h).
#include "game/d_prepare.h"

#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/z_zone.h"
#include "game/d_autotest.h"
#include "game/d_cache.h"
#include "game/d_iwad.h"
#include "game/g_game.h"
#include "game/g_mapinfo.h"
#include "game/g_session.h"
#include "platform/Platform.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_video.h"
#include "sound/s_sound.h"
#include "sys/i_system.h"
#include "sys/i_video.h"
#include "ui/m_menu.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace engine {

namespace {

// The game's levels: every map lump it has (Doom II's MAPxx, Doom's ExMy),
// as episode and map.
std::vector<std::pair<int, int>> levels()
{
    std::vector<std::pair<int, int>> found;
    if (D_Game().gamemode == commercial) {
        for (int map = 1; map <= 99; ++map)
            if (W_CheckNumForName(G_MapName(1, map).c_str()) >= 0)
                found.emplace_back(1, map);
    } else {
        for (int episode = 1; episode <= 9; ++episode)
            for (int map = 1; map <= 9; ++map)
                if (W_CheckNumForName(G_MapName(episode, map).c_str()) >= 0)
                    found.emplace_back(episode, map);
    }
    return found;
}

std::string upper(std::string text)
{
    for (char& c : text)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

void centered(int y, const std::string& text)
{
    M_WriteText((ORIGWIDTH - M_StringWidth(text.c_str())) / 2, y, text.c_str());
}

// The progress: the game, the level about to be prepared (of how many),
// the games waiting after it, how to stop.
void show(const std::string& level, int done, int count, int gamesLeft)
{
    std::memset(screens[0], 0, static_cast<std::size_t>(SCREENWIDTH) * SCREENHEIGHT);
    centered(56, "PREPARING THE CACHE");
    centered(76, upper(D_GameTitle()));
    char line[64];
    std::snprintf(line, sizeof line, "%s  (%d OF %d)", level.c_str(), done + 1, count);
    centered(96, line);
    if (gamesLeft > 0) {
        std::snprintf(line, sizeof line, "%d MORE GAME%s AFTER THIS", gamesLeft,
                      gamesLeft == 1 ? "" : "S");
        centered(116, line);
    }
    centered(170, std::string(1, V_ButtonChar(V_BackButton())) + " STOP");
    platform::video().present(screens[0]);
    AT_Frame();
}

// The back button pressed (Circle; Cross where Circle confirms), or HOME.
bool stopAsked()
{
    auto& system = platform::system();
    if (system.quitRequested())
        system.exit();
    const auto back = platform::input().confirmButton() == platform::ConfirmButton::South
                          ? platform::PadButton::East
                          : platform::PadButton::South;
    return (platform::input().poll().buttons & static_cast<std::uint32_t>(back)) != 0;
}

} // namespace

void D_PrepareCache()
{
    I_SetPalette(W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE));
    S_SetMusicVolume(0); // (each level starts its music)
    R_KeepGeometryOnly();
    // What can no longer be read goes first (only preparing sweeps; PREPARE
    // ALL GAMES did as it began).
    auto& clock = platform::system();
    const std::uint64_t checkStart = clock.microseconds();
    DC_Sweep();
    // Its files checked (quick: each header read): the damaged and missing
    // deleted, their levels made again.
    const std::vector<std::string> damaged = DC_CheckGame();
    I_Printf("precache: the cache checked in %d ms (%d damaged or missing)\n",
             static_cast<int>((clock.microseconds() - checkStart) / 1000),
             static_cast<int>(damaged.size()));
    const std::vector<std::pair<int, int>> list = levels();
    const int gamesLeft = DC_PrepareLeft();
    const std::uint64_t start = clock.microseconds();
    const CacheStats before = DC_Stats();
    int done = 0;
    int skipped = 0;
    bool stopped = false;
    for (const auto& [episode, map] : list) {
        if (stopAsked()) {
            stopped = true;
            DC_CancelPrepare();
            I_Printf("precache: stopped after %d of %d levels\n", done,
                     static_cast<int>(list.size()));
            break;
        }
        show(upper(G_MapName(episode, map)), done, static_cast<int>(list.size()), gamesLeft);
        // Kept already, by this build and from these files, whole: not
        // loaded.
        const std::string name = G_MapName(episode, map);
        if (DC_IsKept("GEO", name) &&
            std::find(damaged.begin(), damaged.end(), name) == damaged.end()) {
            ++done;
            ++skipped;
            continue;
        }
        G_InitNew(sk_medium, episode, map);
        ++done;
        I_Printf("precache: after %s, the largest free block %zu KiB\n",
                 G_MapName(episode, map).c_str(), clock.largestHeapBlock() / 1024);
    }
    I_Printf("precache: %d levels in %d ms: %d kept, %d already kept (%d of them not loaded)\n",
             done, static_cast<int>((clock.microseconds() - start) / 1000),
             DC_Stats().writes - before.writes, DC_Stats().hits - before.hits + skipped, skipped);
    // Every level kept or confirmed: what this game's older files made is
    // left over.
    if (!stopped)
        if (const int dropped = DC_DropStale())
            I_Printf("precache: %d files made from the game's older files removed\n", dropped);
    clock.restart();
    std::abort(); // (restart never returns; said so for the compiler)
}

} // namespace engine
