// SPDX-License-Identifier: GPL-2.0-or-later
//
// HARDCORE: a run of single-player levels with one save, the game's own:
// made as each next level starts and when the player leaves (QUIT GAME, END
// GAME, another game or save chosen), deleted the moment the player dies,
// the run over then. No saving by hand, no cheats. Chosen with the level
// (OPTIONS: GAME: LEVEL's HARDCORE, or the launcher's INFO: HARDCORE, which
// starts the game with -hardcore: at its level, or from the title screen the
// run NEW GAME begins); played on from LOAD GAME's own row.
//
#pragma once

#include "game/g_game.h"

namespace engine {

// Its save's slot: past the menu's (SAVESLOTS of them).
constexpr int kHardcoreSlot = SAVESLOTS;
// The menu's slots and HARDCORE's.
constexpr int kAllSaveSlots = SAVESLOTS + 1;

// The game played is a hardcore run (single player, not a demo).
bool G_Hardcore();

// The next new game (G_StartAtLevel's) hardcore, or not.
void G_ChooseHardcore(bool on);
bool G_HardcoreChosen();

// The game's hooks:
// a new game begins (the one chosen: an earlier run's save gone with it);
void G_HardcoreNewGame();
// a save is about to be loaded (the run played saved first), and loaded:
// a run if it was HARDCORE's;
void G_HardcoreLoading();
void G_HardcoreLoaded(int slot);
// the next level has started: the run saved;
void G_HardcoreLevelStarted();
// the player leaves the game (QUIT GAME, END GAME): the run saved, the
// player alive;
void G_HardcoreLeaving();
// each tic: the player dead, the save deleted, said;
void G_HardcoreTicker();
// the player dead asks to go on (G_DoReborn): true, the run over (the
// title screen next) and not the level again.
bool G_HardcoreRebornEnds();

} // namespace engine
