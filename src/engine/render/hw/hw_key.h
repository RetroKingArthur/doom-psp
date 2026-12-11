// SPDX-License-Identifier: GPL-2.0-or-later
//
// ---------------------------------------------------------------------------
//
// One palette index is reserved as "transparent": it marks the holes in
// masked textures and the view window of the HUD frame. It is the index
// whose colour has the nearest twin in the palette; wherever it would be
// drawn as a real colour (texels, HUD patches, weapon sprites) the twin is
// used instead, which looks the same.
//
#pragma once

#include "render/hw/hw_common.h"

namespace engine::hw {

extern int g_key;
// A second reserved index, as the key: in the HUD frame it darkens the
// scene behind (the partial-invisibility weapon, R_DrawShadeColumn).
extern int g_shade;
extern byte g_keyRemap[256]; // identity, except key -> twin and shade -> its twin
extern int g_black;          // darkest palette index

// Picks them from the palette (once its WADs are read).
void chooseTransparentIndex();
// The frame's 2D drawing made ready for a scene behind it (true) or not.
void prepareHud(bool hardware);

} // namespace engine::hw
