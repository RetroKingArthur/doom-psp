// SPDX-License-Identifier: GPL-2.0-or-later
//
// Demo recording and playback, in the vanilla v1.10 LMP format: a header
// with the game settings, then four bytes per player per tic, ended by a
// 0x80 marker. The state is private; other modules ask through the
// queries below.
//
#pragma once

#include "core/d_ticcmd.h"
#include "core/doomtype.h"

namespace engine {

// -record: allocates the buffer. Recording starts at G_BeginRecording.
void G_RecordDemo(const char* name);
void G_BeginRecording();

// Plays the demo lump `name` at the next tic.
void G_DeferedPlayDemo(const char* name);

// -timedemo: plays a demo as fast as possible, reports the speed and quits.
void G_TimeDemo(const char* name);

// Starts the deferred playback (gameaction ga_playdemo).
void G_DoPlayDemo();

// Called after a death or level completion to allow demos to be cleaned
// up. Returns true if a new demo loop action will take place.
boolean G_CheckDemoStatus();
// A demo being recorded is written (the player quits, or leaves the game).
void G_FinishRecording();

// OPTIONS: GAME: RECORD DEMO: the level played now begins again from its
// start (a demo holds no save: the player as a new game has them), recorded
// into the game's DEMOS folder (game/d_demos) until STOP RECORDING, END
// GAME, QUIT GAME, a new game or a save loaded, or its buffer full; the game
// goes on after. False (said): no room for it, or no name free.
bool G_RecordThisLevel();
// Kept now, the game going on (the player told its name).
void G_StopRecording();
// The game's hooks: a new game has begun (G_DoNewGame: the recording's own
// starts here, another ends it); a save is about to be loaded.
void G_DemoNewGame();
void G_DemoGameLoading();

// For each player's command of a tic: replaces it during playback, records
// it while recording.
void G_DemoTiccmd(ticcmd_t* cmd);

// A new game or a loaded save takes over: playback stops (no end-of-demo
// handling).
void G_StopDemoPlayback();

// A level has started (timing reference for -timedemo).
void G_DemoLevelStarted();

// -playdemo: quit when the demo ends.
void G_SetSingleDemo();

bool G_DemoPlayback();
// A 2024 re-release demo is playing: its weapon buttons name the weapon
// itself, in 4 bits (no fist/chainsaw or shotgun toggling).
bool G_DemoExactWeapons();
bool G_DemoRecording();
bool G_NetDemo();
bool G_SingleDemo();

} // namespace engine
