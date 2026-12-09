// SPDX-License-Identifier: GPL-2.0-or-later
//
// How this run was started: the command-line options, and the game to
// start at once. The names are the variables the original code used.
//
// The engine reads them through D_Options(). They are changed through
// D_EditOptions() by the code that sets them: the command line (d_main),
// a demo's header (g_demo), a network game's settings (d_net), and a new
// game, which clears the playsim options (G_InitNew).
//
#pragma once

#include "core/doomdef.h"

namespace engine {

// The cheats a game can be started with (GameOptions::startcheats).
enum StartCheat
{
    kStartGod = 1,     // god mode (IDDQD)
    kStartArsenal = 2, // every weapon, full ammo, armour and keys (IDKFA)
    kStartNoclip = 4,  // walking through walls (IDCLIP)
    kStartAmmo = 8,    // shots use no ammo
};

struct GameOptions
{
    bool nomonsters = false;  // -nomonsters
    bool respawnparm = false; // -respawn
    bool fastparm = false;    // -fast
    // Deathmatch levels end after this many minutes (-timer, -avg's 20;
    // in a network game, the server's); 0: never.
    int timelimit = 0;
    bool devparm = false; // -devparm

    // The game to start at once (-skill, -episode, -warp, a network game).
    skill_t startskill = sk_baby;
    int startepisode = 0;
    int startmap = 0;
    bool autostart = false;

    // Where a new game from the menu starts: the launcher's add-ons spread
    // over other slots (a Master Level on MAP25) start there.
    int firstmap = 1;

    // Cheats on from each level's start, in a game played alone (not a
    // network game, nor a demo recorded or played): GAME DETAILS' (-iddqd,
    // -idkfa, -idclip, -infiniteammo). StartCheat's bits.
    int startcheats = 0;

    bool singletics = false;   // one tic per frame (-singletics, -timedemo)
    bool nodrawers = false;    // -nodraw: no display (timing)
    bool modifiedgame = false; // PWADs loaded
};

namespace options_internal {
// Read it through D_Options(), change it through D_EditOptions().
extern GameOptions g_options;
} // namespace options_internal

inline const GameOptions& D_Options()
{
    return options_internal::g_options;
}

inline GameOptions& D_EditOptions()
{
    return options_internal::g_options;
}

} // namespace engine
