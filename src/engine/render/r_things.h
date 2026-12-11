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
//	Rendering of moving objects, sprites.
//
//-----------------------------------------------------------------------------


#pragma once

#include "render/r_interp.h"

namespace engine {

constexpr auto MAXVISSPRITES = 128;

// The picture a thing shows the view from its place this frame: its
// sprite's frame, turned as it is seen. Both renderers draw things by it.
struct ThingPicture
{
    int lump; // the sprite lump, counted from the first; -1: none, not drawn
    bool flip;
};
ThingPicture R_ThingPicture(const mobj_t* thing, const InterpPlace& place);


// Constant arrays used for psprite clipping
//  and initializing clipping.

// vars for R_DrawMaskedColumn


void R_DrawMaskedColumn(column_t* column);


// The things of a sector, lit at `lightlevel` (the sector's, or Boom's
// between its floor and ceiling lights).
void R_AddSprites(sector_t* sec, int lightlevel);
void R_AddPSprites();
void R_DrawSprites();
void R_InitSprites(const char* const* namelist);
void R_ClearSprites();
void R_DrawMasked();

// Draws the weapon sprites into the view window (after R_SetupFrame).
void R_DrawPlayerSprites();

void R_ClipVisSprite(vissprite_t* vis, int xl, int xh);

} // namespace engine
