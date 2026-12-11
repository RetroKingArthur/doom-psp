// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's view effects (r_boom.cpp), shared by the software and hardware
// renderers, for Boom maps (P_Rules().boom): fake floors and ceilings
// (deep water, line special 242), lighting from another sector (213,
// 261), per-sector skies (271, 272) and translucent middle textures (260).
//
#pragma once

#include "core/doomtype.h"
#include "render/r_defs.h"

namespace engine {

// The sector as the view sees it: `sec` itself, or `temp` filled with the
// heights, pictures and light that its control sector (242) shows from
// where the view is. Sets the light its floor and ceiling are drawn with
// (their own, 213/261, or the control sector's). `back`: the far side of
// a wall (its pictures are not changed).
sector_t* R_FakeFlat(sector_t* sec, sector_t* temp, int* floorlight, int* ceilinglight, bool back);

// The translucency table of a line's middle texture: lump < 0 Boom's
// standard one (or the WAD's TRANMAP), else that lump. [behind * 256 +
// texture] gives the colour drawn.
const byte* R_TranMap(int lump);
// A new game (palette): the standard table is built again on next use.
void R_ForgetTranMap();

// The sky a sector shows on its sky ceiling or floor, given by a line
// (271: as the line's upper texture is drawn, 272: mirrored).
struct SkyTransfer
{
    int texture;
    fixed_t columnOffset; // added to the view angle (the side's x offset)
    fixed_t rowOffset;    // the side's y offset
    bool flip;
};
SkyTransfer R_SkyTransfer(int line);

} // namespace engine
