// SPDX-License-Identifier: GPL-2.0-or-later
//
// Skies.
//
// The main sky is drawn first, behind everything; sky surfaces only write
// depth, so it shows through them. Other skies in the same view (Boom's
// transfers in some sectors, ID24's flats as skies) are drawn after the
// scene where their surfaces still show: those surfaces mark the stencil
// (Renderer3D::setSkyMark).
//
#pragma once

#include "render/hw/hw_common.h"
#include "render/r_local.h"

namespace engine::hw {

// Which sky is the level's main one (once a level is loaded).
void chooseMainSky();

// A frame's skies start: none but the main one yet.
void startSkies();

// A sky surface's sky, as the software renderer picks it (R_Subsector): a
// Boom transfer (line + 1), an ID24 flat's sky (-(texture + 1)), or the
// level's own (0).
int skyKeyOf(const sector_t* real, const sector_t* seen, bool ceiling);
// The stencil mark of a sky surface showing `key`: 0 for the main sky (or
// past 15 others, which show as the main one).
int skyMark(int key);

// The main sky, behind everything.
void drawSky();
// The other skies the scene showed, each where its surfaces still show.
void drawOtherSkies();

} // namespace engine::hw
