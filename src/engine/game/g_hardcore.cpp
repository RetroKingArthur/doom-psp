// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/g_hardcore.h"

#include "core/doomstat.h"
#include "core/per_game.h"
#include "game/d_main.h"
#include "game/g_demo.h"
#include "game/g_mapinfo.h"
#include "game/g_session.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstdio>

namespace engine {

namespace {

bool g_on = false;     // the game played is a run
bool g_chosen = false; // the next new game is
bool g_dead = false;   // the run's player died: its save gone

bool playable()
{
    return !G_Session().netgame && !G_DemoPlayback() && !G_DemoRecording();
}

player_t& player()
{
    return players[G_Session().consoleplayer];
}

// The run saved where it is (a level being played, its player alive).
void save()
{
    if (!G_Hardcore() || g_dead || G_Session().gamestate != GS_LEVEL || !player().mo ||
        player().playerstate == PST_DEAD)
        return;
    static const char* const kSkills[] = {"ITYTD", "HNTR", "HMP", "UV", "NM"};
    const std::string where = G_MapName(
        D_Game().gamemode == commercial ? 1 : G_Session().gameepisode, G_Session().gamemap);
    char description[SAVESTRINGSIZE];
    std::snprintf(description, sizeof description, "HARDCORE %s %s", where.c_str(),
                  kSkills[std::clamp(static_cast<int>(G_Session().gameskill), 0, 4)]);
    G_SaveNow(kHardcoreSlot, description);
    player().message = "HARDCORE: SAVED";
}

// The run's save gone (the run over, or another begun).
void forget()
{
    if (platform::saveStorage().remove(kHardcoreSlot))
        I_Printf("hardcore: slot %d empty (the run's save, if any, deleted)\n", kHardcoreSlot);
    G_SaveSlotEmptied(kHardcoreSlot);
}

} // namespace

PER_GAME(g_on, g_chosen, g_dead);

bool G_Hardcore()
{
    return g_on && playable();
}

void G_ChooseHardcore(bool on)
{
    g_chosen = on;
}

bool G_HardcoreChosen()
{
    return g_chosen;
}

void G_HardcoreNewGame()
{
    save(); // (a run left for another game: kept where it was)
    g_on = g_chosen && playable();
    g_chosen = false;
    g_dead = false;
    if (g_on) {
        forget(); // (one run a game: the one before, gone)
        I_Printf("hardcore: a run begins\n");
    }
}

void G_HardcoreLoading()
{
    save();
}

void G_HardcoreLoaded(int slot)
{
    g_on = slot == kHardcoreSlot && playable();
    g_chosen = false; // (a game loaded instead of NEW GAME's run)
    g_dead = false;
    if (g_on)
        I_Printf("hardcore: the run played on\n");
}

void G_HardcoreLevelStarted()
{
    g_dead = false;
    save();
}

void G_HardcoreLeaving()
{
    save();
}

void G_HardcoreTicker()
{
    if (!G_Hardcore() || g_dead || G_Session().gamestate != GS_LEVEL ||
        player().playerstate != PST_DEAD)
        return;
    g_dead = true;
    forget();
    player().message = "HARDCORE: YOUR RUN IS OVER";
    I_Printf("hardcore: the player died, the run is over\n");
}

bool G_HardcoreRebornEnds()
{
    if (!G_Hardcore())
        return false;
    g_on = false;
    g_dead = false;
    D_StartTitle();
    D_DoAdvanceDemo(); // (the title's first page before it is drawn)
    return true;
}

} // namespace engine
