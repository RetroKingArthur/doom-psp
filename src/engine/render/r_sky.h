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
//	Sky rendering.
//
//-----------------------------------------------------------------------------


#pragma once

#include "core/m_fixed.h"

namespace engine {

// SKY, store the number for name.
constexpr const char* SKYFLATNAME = "F_SKY1";

// The sky map is 256*128*4 maps.
constexpr auto ANGLETOSKYSHIFT = 22;


// Called whenever the view size changes.
void R_InitSkyMap();

// ID24's SKYDEFS: read once the textures are (at start-up).
void R_LoadSkyDefs();
// The level's sky is chosen: a fire sky starts burning.
void R_SkyLevelStarted();
// Each tic: a fire sky burns on, skies scroll.
void R_SkyTicker();

// One layer of a sky as drawn: the texture, its row at the middle of the
// view (mid), how far it has scrolled (sky columns, units), and how many
// texture columns and rows a screen one takes (fixed point). A masked
// layer (a SKYDEFS foreground) shows what is behind its palette index 0.
struct SkyLayer
{
    int texture;
    fixed_t mid;
    fixed_t xoffset;
    fixed_t yoffset;
    fixed_t xscale;
    fixed_t yscale;
    bool masked;
};
// The layers a sky texture is drawn as (1, or 2 with a foreground).
int R_SkyLayers(int texture, SkyLayer layers[2]);
// SKYDEFS' flatmapping: the level's sectors with a mapped flat get the sky
// flat and that sky (sector_t::floorsky, ceilingsky).
void R_MapSkyFlats();

} // namespace engine
