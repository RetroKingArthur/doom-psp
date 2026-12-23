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
//   Duh.
//
//-----------------------------------------------------------------------------


#pragma once

#include "core/d_event.h"
#include "core/doomdef.h"
#include "core/m_fixed.h"
#include "game/m_settings.h"

#include <cstddef>
#include <string>
#include <vector>

namespace engine {

// Length of a save game description, including the terminating NUL.
constexpr int SAVESTRINGSIZE = 24;


//
// GAME
//
void G_DeathMatchSpawnPlayer(int playernum);

void G_InitNew(skill_t skill, int episode, int map);

// Can be called by the startup code or M_Responder.
// A normal game starts at map 1,
// but a warp test can start elsewhere
void G_DeferedInitNew(skill_t skill, int episode, int map);
// GAME DETAILS' levels finished (d_records): the next game started (a level
// chosen: -warp, IDCLEV) does not count; a cheat used, this one no longer;
// whether this one's do.
void G_NextGameNotCounted();
void G_MarkCheated();
bool G_LevelsCount();
// HARDCORE's own (d_records' RecordKind::Hardcore): a run's levels count
// wherever it began (a level chosen too), played without help the same.
bool G_HardcoreLevelsCount();

// The settings page's GAME: the game's levels (episode, map: for DOOM II and
// its kind the episode is 1), each one there is; a new game at one, as
// IDCLEV (not counted) — not in a network game nor a demo.
struct GameLevel
{
    int episode;
    int map;
};
std::vector<GameLevel> G_Levels();
bool G_CanChooseLevel();
// The game's title picture: TITLEPIC, or INTERPIC where there is none (the
// BFG Edition's DOOM II); -1 if neither.
int G_TitleLump();
void G_StartAtLevel(skill_t skill, const GameLevel& level);
// The cheats there (StartCheat's bits): whether they can be used now (a
// level played alone: no network game, no demo), those on, one switched
// on or off (kStartArsenal: given, as IDKFA). Any marks the game cheated.
bool G_CheatsAllowed();
int G_CheatsOn();
void G_SetCheat(int cheat, bool on);


// Can be called by the startup code or M_Responder,
// calls P_SetupLevel or W_EnterWorld.
// Loads the saved game in a slot (0 .. SAVESLOTS-1) at the next tic.
void G_LoadGame(int slot);

// Number of save slots shown in the menus.
constexpr int SAVESLOTS = 6;

// Description of the saved game in a slot (SAVESTRINGSIZE bytes incl. NUL).
// Returns false for an empty slot.
boolean G_SaveSlotDescription(int slot, char* out);
// A save made at once (HARDCORE's), as the menu's is at the next tic.
void G_SaveNow(int slot, const char* description);
// The game's own saves (HARDCORE's, AUTO SAVE's: game/g_saveslots): whether
// one can be made now (a level played alone, not a demo, its player alive),
// and where, for its name ("MAP01 HMP").
bool G_CanSaveItself();
std::string G_SavePlace();
// The slot is empty now (its save deleted).
void G_SaveSlotEmptied(int slot);


// Called by M_Responder.
void G_SaveGame(int slot, const char* description);

// Whether a key is held, as seen by the command builder.
bool G_GameKeyDown(int key);

// WEAPON SELECT (HOLD) held: the weapon chosen, and those before and after
// it (weapontype_t; wp_nochange: none). False: not held.
bool G_WeaponChoice(int& chosen, int& before, int& after);

// Whether the level being finished was left by its secret exit.
bool G_SecretExit();
void G_ExitLevel();
void G_SecretExitLevel();
// ID24's resetting exits (2069-2074): as those, the players starting the
// next level as new (a pistol start).
void G_ExitLevelResettingInventory(bool secret);

void G_WorldDone();
// Whether map `map` (any episode) was finished since the game started (the
// intermission's ID24 animations splat finished maps).
bool G_MapVisited(int map);

void G_Ticker();
// The consistancy a command for `tic` carries for `player` (a bot's, as
// G_BuildTiccmd fills this player's).
short G_Consistancy(int player, int tic);
boolean G_Responder(event_t* ev);

void G_ScreenShot();

// Save game image to/from memory (used by the file functions above and by
// the save/load round-trip test).
std::vector<byte> G_SaveGameToBuffer(const char* description);
boolean G_LoadGameFromBuffer(const byte* data, std::size_t size);

// What a save is, read from its start (its description, level, players)
// without loading it; false if it is not a save of this port.
struct SaveSummary
{
    std::string description;
    int skill = 0;
    int episode = 1;
    int map = 1;
    bool players[MAXPLAYERS] = {};
    int numPlayers() const;
};
bool G_ReadSaveSummary(const byte* data, std::size_t size, SaveSummary& summary);

// A network game continuing a saved game: every console loads the same
// save (the host's, sent to the others) at the next tic, as -loadgame
// does. Then each of the game's `numPlayers` players the save had not is
// put in at its start (a deathmatch spot in deathmatch), new; a player
// the save had beyond them leaves at the first tic (not in the game).
void G_LoadNetGame(const std::vector<byte>& data, int numPlayers);

// A new level: the queue of dead players' bodies starts empty.
void G_ResetBodyQueue();

// Key, mouse and joystick bindings: see game/m_settings.h.

// Movement speeds [walk, run].
extern const fixed_t (&forwardmove)[2];
extern const fixed_t (&sidemove)[2];

// -turbo: scales the movement speeds (percent).
void G_SetTurbo(int scale);

} // namespace engine
