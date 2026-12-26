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
//	System specific interface stuff.
//
//-----------------------------------------------------------------------------


#pragma once
#include "play/d_player.h"
#include "render/r_data.h"

namespace engine {


//
// POV related.
//


// Marks the lines, sectors and things a search has visited: a mark equal
// to R_ValidCount() is from the current search. R_NewValidCount() starts a
// new one (the renderer each frame, the playsim's searches).
namespace validcount_internal {
extern int g_validcount;
} // namespace validcount_internal

inline int R_ValidCount()
{
    return validcount_internal::g_validcount;
}

void R_NewValidCount();


//
// Lighting LUT.
// Used for z-depth cuing per column/row,
//  and other lighting effects (sector ambient, flash).
//

// Lighting constants.
// Now why not 32 levels here?
constexpr auto LIGHTLEVELS = 16;
constexpr auto LIGHTSEGSHIFT = 4;

constexpr auto MAXLIGHTSCALE = 48;
constexpr auto LIGHTSCALESHIFT = 12;
constexpr auto MAXLIGHTZ = 128;
constexpr auto LIGHTZSHIFT = 20;


// Number of diminishing brightness levels.
// There a 0-31, i.e. 32 LUT in the COLORMAP lump.
constexpr auto NUMCOLORMAPS = 32;


// Blocky/low detail mode.
//B remove this?
//  0 = high, 1 = low


//
// Function pointers to switch refresh/drawing functions.
// Used to select shadow mode etc.
//
// No shadow effects on floors.


//
// Utility functions.
int R_PointOnSide(fixed_t x, fixed_t y, node_t* node);

int R_PointOnSegSide(fixed_t x, fixed_t y, seg_t* line);

angle_t R_PointToAngle(fixed_t x, fixed_t y);

angle_t R_PointToAngle2(fixed_t x1, fixed_t y1, fixed_t x2, fixed_t y2);

// The angle of (x, y) from the origin, and of (x2, y2) seen from (x1, y1):
// R_PointToAngle2's, without moving the view to (x1, y1) as it does. For code
// that runs while a frame is drawn (the bots' commands, made in NetUpdate
// between the view's parts: a moved view draws the rest from a bot's place).
angle_t R_AngleOf(fixed_t x, fixed_t y);
angle_t R_AngleFromTo(fixed_t x1, fixed_t y1, fixed_t x2, fixed_t y2);

fixed_t R_PointToDist(fixed_t x, fixed_t y);


fixed_t R_ScaleFromGlobalAngle(angle_t visangle);

subsector_t* R_PointInSubsector(fixed_t x, fixed_t y);


//
// REFRESH - the actual rendering functions.
//

// Called by G_Drawer.
void R_RenderPlayerView(player_t* player);

// Sets up the view (position, lighting, validcount) for the given player.
void R_SetupFrame(player_t* player);

// Called by startup code.
void R_Init();

// Called by M_Responder.
void R_SetViewSize(int blocks, int detail);
// The view's size and DETAIL as the settings have them (AUTO's DETAIL LOW
// counted as it is made: render/r_quality), from the next frame.
void R_ApplyViewSettings();


} // namespace engine
