// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hardware rendering of the 3D view (platform::Renderer3D).
//
// The software renderer stays the reference: it draws the view whenever
// hardware rendering is off or unavailable, during screen wipes, and in
// every test that compares frames. In hardware mode the view window of the
// indexed frame is filled with a transparent index, the weapon and HUD are
// still drawn there in software, and the backend composites that frame over
// the hardware-drawn scene. Game logic is identical in both modes.
//
#pragma once

#include "play/d_player.h"

#include <string>

namespace engine {

// Called once by R_Init: picks the transparent index and sizes the caches.
void R_HwInit();

// Called by P_SetupLevel once a level is loaded.
void R_HwLevelLoaded();
// Preparing the cache (-precache): a level loaded only has its geometry
// built (and kept), even with hardware rendering off; nothing else.
void R_HwGeometryOnly(bool on);
// How many of a game's levels (its cache folder, DC_SetGame) have their
// geometry kept, readable by this build: the launcher's GAME DETAILS.
int R_HwKeptLevels(const std::string& game);
// A wall texture's pixels changed (a fire sky): its image is converted
// again when next drawn.
void R_HwTextureChanged(int tex);

// Whether this frame's view should be drawn by the hardware (the setting is
// on and the platform has a renderer). Also when the frame ends a screen
// wipe: the wipe melts the indexed frame, whose view window then holds the
// transparent index, over the scene, redrawn for each step of the melt
// (R_HwRedrawScene).
bool R_HwShouldRender();

// During a screen wipe into a hardware-drawn view: draws the scene again
// for this step of the melt, leaving the indexed frame alone.
void R_HwRedrawScene(player_t* player);

// Remaps the transparent index to its twin (identity otherwise): for
// indexed images shown over a scene that were drawn without that care
// (the screen a wipe starts from).
const byte* R_HwKeyRemap();
// The palette index the hardware path keeps see-through (its 3D view shows
// there in the frame drawn over it).
int R_HwKey();

// Called before a screen wipe captures the previous frame: if that frame's
// view was drawn by the hardware, puts a software rendering of it (or black,
// after a level change) into the indexed frame, which the wipe reads.
void R_HwPrepareWipe(player_t* player);

// Prepares the frame's 2D drawing for hardware (true) or software (false)
// rendering: keeps the transparent index out of HUD patches and weapon
// sprites. Call before anything is drawn in the frame.
void R_HwBeginFrame(bool hardware);

// Draws the player's view with the hardware, then the weapon sprites in
// software.
void R_HwRenderPlayerView(player_t* player);

} // namespace engine
