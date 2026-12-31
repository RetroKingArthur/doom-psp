// SPDX-License-Identifier: GPL-2.0-or-later
//
// Skies.
//
// Sky surfaces only write depth, and mark the stencil with their sky
// (Renderer3D::setSkyMark): the main one, or another in the same view
// (Boom's transfers in some sectors, ID24's flats as skies). After the
// scene each sky is drawn where its surfaces still show, as the software
// renderer draws it only on sky planes: a view showing no sky draws none.
//
#pragma once

#include "render/hw/hw_common.h"
#include "render/r_local.h"

namespace engine::hw {

// Which sky is the level's main one (once a level is loaded).
void chooseMainSky();

// A frame's skies start: none yet.
void startSkies();

// A sky surface's sky, as the software renderer picks it (R_Subsector): a
// Boom transfer (line + 1), an ID24 flat's sky (-(texture + 1)), or the
// level's own (0).
int skyKeyOf(const sector_t* real, const sector_t* seen, bool ceiling);
// The stencil mark of a sky surface showing `key` (1 to 15; past 15 skies,
// the others show as the main one).
int skyMark(int key);

// The skies the scene showed, each where its surfaces still show.
void drawSkies();

} // namespace engine::hw
