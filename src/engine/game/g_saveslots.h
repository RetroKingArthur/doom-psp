// SPDX-License-Identifier: GPL-2.0-or-later
//
// A game's save slots: the menu's (SAVESLOTS of them, saved by hand), then
// the game's own, saved by itself: HARDCORE's run (game/g_hardcore) and
// AUTO SAVE's (game/g_autosave). LOAD GAME lists the game's own after the
// menu's, while they hold a save.
//
#pragma once

#include "game/g_game.h"

namespace engine {

constexpr int kHardcoreSlot = SAVESLOTS;
constexpr int kAutoSaveSlot = SAVESLOTS + 1;
// The menu's slots and the game's own.
constexpr int kAllSaveSlots = SAVESLOTS + 2;

} // namespace engine
