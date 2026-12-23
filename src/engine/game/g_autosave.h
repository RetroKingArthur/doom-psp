// SPDX-License-Identifier: GPL-2.0-or-later
//
// AUTO SAVE (OPTIONS: GAME): the game saves itself into its own slot
// (kAutoSaveSlot: LOAD GAME's AUTOSAVE row) as each next level starts (the
// one before finished) and as the player leaves (QUIT GAME, END GAME). Off
// unless chosen, and chosen for each game apart: kept in the game's own
// options file (GameFiles::gameOptionsFile), not default.cfg. Not in a
// HARDCORE run (it saves itself), a network game or a demo.
//
#pragma once

#include <string>

namespace engine {

// The game played (its save id, else its title: as DR_SetGame): its choice
// read.
void G_AutoSaveSetGame(const std::string& game);

bool G_AutoSaveOn();
// Chosen for the game played: kept in its options file.
void G_ChooseAutoSave(bool on);

// The game's hooks: the next level has started; the player leaves the game.
void G_AutoSaveLevelStarted();
void G_AutoSaveLeaving();

} // namespace engine
