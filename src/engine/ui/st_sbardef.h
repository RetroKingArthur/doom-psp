// SPDX-License-Identifier: GPL-2.0-or-later
//
// ID24's SBARDEF: a WAD's own status bars, as a tree of elements
// (graphics, animations, the face, numbers) shown when their conditions
// hold (weapons, ammo, items, the game). Bar 0 is drawn where the
// original status bar is; the first full-screen one over the view at the
// largest screen size.

#pragma once

#include "core/doomtype.h"

namespace engine {

struct player_t;

// Reads the SBARDEF lump (false: there is none, or it is no status bar).
bool SB_Load();
bool SB_Active();
// Each tic: animations step on.
void SB_Ticker();
// Draws bar 0 (the status bar's place) or the full-screen bar (over the
// view); false if the WAD has no such bar.
bool SB_DrawStatusBar(const player_t* player);
bool SB_DrawFullscreen(const player_t* player);
// Whether the game's WADs have a full-screen HUD of their own (HUD: THE WAD'S).
bool SB_HasFullscreen();

} // namespace engine
