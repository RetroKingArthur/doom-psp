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
//	Status bar code.
//	Does the face/direction indicator animatin.
//	Does palette indicators as well (red pain/berserk, bright pickup)
//
//-----------------------------------------------------------------------------

#pragma once
#include "core/doomtype.h"
#include "core/d_event.h"

namespace engine {

struct patch_t;


// Size of statusbar.
// Now sensitive for scaling.
constexpr auto ST_HEIGHT = 32 * SCREEN_MUL;
constexpr auto ST_WIDTH = ORIGWIDTH;            // (in the classic screen's coordinates)
constexpr auto ST_Y = (ORIGHEIGHT - ST_HEIGHT); // (the classic screen's rows)


//
// STATUS BAR
//

// Called by main loop.
boolean ST_Responder(event_t* ev);

// Called by main loop.
void ST_Ticker();

// Called by main loop.
void ST_Drawer(boolean fullscreen, boolean refresh);

// Changes when the status bar's face does, which animates even while the
// game is paused (for D_Display).
int ST_DisplayKey();

// The face shown now, and the face's background (for SBARDEF's bars).
patch_t* ST_FacePatch();
patch_t* ST_FaceBackPatch();

// Health, armor, keys and ammo over a full-screen view (no status bar).
// Drawn after the view each frame.
void ST_DrawFullscreenHud();
// The frame's rows our HUD (CORNERS, ONE LINE) takes at its bottom middle,
// at its SIZE: its face, else its numbers (ui/hud_layout's places).
int ST_FullscreenHudRows();

// WEAPON SELECT (HOLD), while it is held: the weapons to choose from.
void ST_DrawWeaponChoice();

// Called when the console player is spawned on each level.
void ST_Start();

// Called by startup code.
void ST_Init();


// States for status bar code.
enum st_stateenum_t
{
    AutomapState,
    FirstPersonState
};


// States for the chat code.
enum st_chatstateenum_t
{
    StartChatState,
    WaitDestState,
    GetChatState
};

} // namespace engine
