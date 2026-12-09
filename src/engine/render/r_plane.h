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
//	Refresh, visplane stuff (floor, ceilings).
//
//-----------------------------------------------------------------------------


#pragma once
#include "render/r_data.h"

namespace engine {


// Visplane related.


void R_InitPlanes();
void R_ClearPlanes();


void R_DrawPlanes();

// A plane's picnum with PL_SKYFLAT is a sky given by a line (Boom's sky
// transfers): PL_SKYFLAT | line number.
constexpr int PL_SKYFLAT = 0x40000000;
// ...and with PL_SKYTEXTURE too, a sky texture's (ID24's SKYDEFS
// flatmapping): PL_SKYFLAT | PL_SKYTEXTURE | texture.
constexpr int PL_SKYTEXTURE = 0x20000000;

// (colormap: null for the view's.)
visplane_t* R_FindPlane(fixed_t height, int picnum, int lightlevel, fixed_t xoffs = 0,
                        fixed_t yoffs = 0, const lighttable_t* colormap = nullptr,
                        angle_t rotation = 0);

visplane_t* R_CheckPlane(visplane_t* pl, int start, int stop);

} // namespace engine
