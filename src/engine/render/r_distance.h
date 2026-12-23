// SPDX-License-Identifier: GPL-2.0-or-later
//
// GRAPHICS: DRAW DISTANCE, for whichever renderer draws the view (render/
// r_renderer decides): how far it goes, FULL (all of it, as Doom), FAR,
// MEDIUM, NEAR, or AUTO (nearer while the frame rate is low). The hardware
// renderer stops its walk there and fogs to black from half way; the
// software one stops its walk there and darkens its light to black from
// half way (R_FadeLight). One place for both: the setting means the same
// whichever draws.
//
#pragma once

namespace engine {

// This frame's distance, in map units (0: all of it). Asked once a frame,
// as the view is drawn: AUTO times the frames by it.
float R_FrameDrawDistance();

// Whether the renderer drawing the view now can stop at a distance (the
// hardware one where its chip fogs by distance; the software one always):
// the settings page shows DRAW DISTANCE only then.
bool R_DrawDistanceWorks();

} // namespace engine
