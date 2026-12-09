// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
// DESCRIPTION:
//   All the global variables that store the internal state.
//   Theoretically speaking, the internal state of the engine
//    should be found by looking at the variables collected
//    here, and every relevant module will have to include
//    this header file.
//   In practice, things are a bit messy.
//
//-----------------------------------------------------------------------------


#pragma once
// We need globally shared data structures,
//  for defining the global state variables.
#include "core/doomdata.h"
#include "game/d_net.h"

// We need the playr data structure as well.
#include "play/d_player.h"

namespace engine {


// Command line parameters: see game/d_options.h.


// -----------------------------------------------------
// The game being played: shareware, registered, retail or commercial
// (Doom II and Final Doom), which mission, and the language. Decided at
// start-up by game/d_iwad.cpp, the only code that sets it.
//
struct GameIdentity
{
    GameMode_t gamemode = indetermined;
    GameMission_t gamemission = doom;
    Language_t language = english;
};

namespace game_internal {
extern GameIdentity g_game; // set by d_iwad.cpp; read it through D_Game()
} // namespace game_internal

inline const GameIdentity& D_Game()
{
    return game_internal::g_game;
}

// The original executable whose game logic the game plays: the v1.9
// releases differ in a few details (a charging lost soul hitting the floor,
// which deaths end an episode, teleporting heights). Chosen from the game
// the way Chocolate Doom chooses by default: Ultimate Doom's, Final Doom's
// (TNT, Plutonia: the first Final Doom executable), else Doom II's and
// registered Doom's v1.9. Vanilla demos and network games with Chocolate
// Doom depend on it.
enum class GameVersion
{
    Doom19,
    Ultimate,
    Final
};

inline GameVersion D_GameVersion()
{
    if (D_Game().gamemode == retail)
        return GameVersion::Ultimate;
    if (D_Game().gamemode == commercial &&
        (D_Game().gamemission == pack_tnt || D_Game().gamemission == pack_plut))
        return GameVersion::Final;
    return GameVersion::Doom19;
}


// -------------------------------------------
// Selected skill type, map etc.
//


// Selected by user.

// Nightmare mode flag, single player.

// Netgame? Only true if >1 player.

// Flag: true only if started as net deathmatch.
// An enum might handle altdeath/cooperative better.

// -------------------------
// Internal parameters for sound rendering.
// These have been taken from the DOS version,
//  but are not (yet) supported with Linux
//  (e.g. no sound volume adjustment with menu.

// These are not used, but should be (menu).
// From m_menu.c:
//  Sound FX volume has default, 0 - 15
//  Music volume has default, 0 - 15
// These are multiplied by 8.

// Current music/sfx card - index useless
//  w/o a reference LUT in a sound module.
// Ideally, this would use indices found
//  in: /usr/include/linux/soundcard.h


// -------------------------
// Status flags for refresh.
//


// Player taking events, and displaying.


// The level's timer, totals and spawn spots: see play/p_level.h
// (P_LevelState()).


// No demo: a human player is in charge (demo state: game/g_demo.h).
// Disables save/end game when false.


//-----------------------------
// Internal parameters, fixed.
// These are set by the engine, and not changed
//  according to user inputs. Partly load from
//  WAD, partly set at startup time.


// Bookkeeping on players - state.
extern player_t players[MAXPLAYERS];

// Alive? Disconnected?


// Intermission stats.
// Parameters for world map / intermission.


// LUT of ammunition limits for each kind.
// This doubles with BackPack powerup item.


//-----------------------------------------
// Internal parameters, used for engine.
//

// File handling stuff.

// if true, load all graphics at level load


// wipegamestate can be set to -1
//  to force a wipe on the next draw


// Netgame stuff (buffers and pointers, i.e. indices).


// This points inside doomcom.


} // namespace engine
