// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hardware rendering of the 3D view (platform::Renderer3D).
//
// The software renderer stays the reference: it draws the view whenever
// hardware rendering is off or unavailable, the screen a wipe starts from,
// and in every test that compares frames. In hardware mode the view window
// of the indexed frame is filled with a transparent index, the weapon and
// HUD are still drawn there in software, and the backend composites that
// frame over the hardware-drawn scene. Game logic is identical in both
// modes.
//
// For render/r_renderer, which the game draws through; nothing else
// includes this.
//
#pragma once

#include "render/r_renderer.h"

#include <string>

namespace engine {

ViewRenderer& R_HardwareRenderer();

// Whether the hardware draws the views now: the setting is on, the platform
// has a renderer and the level's geometry fits.
bool R_HardwareDraws();
// Before a frame drawn in hardware: its scene's memory taken (where the
// zone gives it); false, none: the level drawn in software. (Given back
// with the level, or as SOFTWARE is chosen.)
bool R_HardwareReady();
// The setting is on and the platform has a renderer, but this level's
// geometry did not fit: it is drawn in software.
bool R_HardwareTooBig();
// The palette index it keeps see-through in the indexed frame (its scene
// shows there).
int R_HardwareKey();

// R_DimFrame's part in this renderer: when the frame lies over its scene,
// `dim` (256 entries, each colour to its dimmed one) given what darkens the
// scene where it shows through, `opacity` of 255 black.
void R_HardwareDimScene(byte* dim, int opacity);

// See R_KeepGeometryOnly and R_KeptLevels.
void R_HardwareGeometryOnly();
int R_HardwareKeptLevels(const std::string& game);

} // namespace engine
