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
//  Refresh module, data I/O, caching, retrieval of graphics
//  by name.
//
//-----------------------------------------------------------------------------


#pragma once
#include "render/r_defs.h"
#include "render/r_state.h"

namespace engine {


// Retrieve column data for span blitting.
byte* R_GetColumn(int tex, int col);

// The posts of column `col` when it comes from a single patch (what masked
// drawing uses), or nullptr for a composite column.
column_t* R_GetColumnPosts(int tex, int col);
// The texture's pixels, column by column (each `height` bytes), made its
// own to change (a fire sky): no longer read from its patches.
byte* R_TextureOwnPixels(int tex);
// A column as posts for drawing it see-through (a masked middle texture):
// a patch's own, or built from what the patches of a column made of
// several cover.
column_t* R_GetMaskedColumn(int tex, int col);

// Texture metadata for the hardware renderer.
int R_TextureCount();
int R_FlatCount();
int R_SpriteLumpCount();
int R_TextureWrapWidth(int tex); // columns repeat at this power of two
int R_TextureHeight(int tex);
int R_TextureWidth(int tex);


// I/O, setting up the stuff.
void R_InitData();
void R_PrecacheLevel();


// Retrieval.
// Floor/ceiling opaque texture tiles,
// lookup by name. For animation?
int R_FlatNumForName(const char* name);
// The flat's number, or -1 if there is no such flat.
int R_CheckFlatNumForName(const char* name);

// Colormaps: COLORMAP is number 0, Boom's custom ones (C_START..C_END)
// follow. -1 for a name that is none.
int R_ColormapNumForName(const char* name);
const lighttable_t* R_Colormap(int number);
// The view's colormap this frame (Boom's 242: by where the view is in a
// deep-water sector), and the one a sector is drawn with (its ID24 tint,
// else the view's).
void R_SetFrameColormap(int number);
const lighttable_t* R_FrameColormap();
const lighttable_t* R_SectorColormap(const sector_t* sector);
// A light row of the usual colormap, as the same row of another.
// (Non-const, as the drawers' colormap pointers are: the tables are only
// read.)
inline lighttable_t* R_Rebase(lighttable_t* row, const lighttable_t* colormap,
                              const lighttable_t* usual)
{
    return colormap == usual ? row : const_cast<lighttable_t*>(colormap) + (row - usual);
}


// Called by P_Ticker for switches and animations,
// returns the texture number for the texture name.
int R_TextureNumForName(const char* name);
int R_CheckTextureNumForName(const char* name);

} // namespace engine
