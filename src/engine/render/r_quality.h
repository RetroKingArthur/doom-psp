// SPDX-License-Identifier: GPL-2.0-or-later
//
// How much of the view is drawn, for whichever renderer draws it (render/
// r_renderer decides): GRAPHICS' DRAW DISTANCE and DETAIL as set, or, with
// AUTO, steps taken while the frame rate is below its own, the cheapest to
// the eye first, and undone in turn once there is room again:
//   1. DETAIL LOW (the software renderer's; AUTO DETAIL),
//   2. drawing nearer, down to DRAW DISTANCE (FULL: not at all),
//   3. SMALLER: at NATIVE, the software view at WIDE's frame, fewer pixels
//      scaled up (AUTO SMALLER; off unless chosen).
// The hardware renderer has only the distance (where its chip fogs by
// distance). Drawing only: the game is the same whatever is drawn.
//
#pragma once

#include <string>

namespace engine {

struct ViewQuality
{
    float distance = 0;     // how far the view goes, in map units; 0: all of it
    bool lowDetail = false; // AUTO's DETAIL LOW
    bool smaller = false;   // AUTO's SMALLER
};

// This frame's, asked once a frame as the view is drawn: AUTO steps by the
// frame rate it sees.
const ViewQuality& R_FrameQuality();
// As decided last (the view's size, the frame's, the settings page).
const ViewQuality& R_Quality();

// Whether the renderer drawing the view now can stop at a distance (the
// hardware one where its chip fogs by distance; the software one always):
// the settings page shows DRAW DISTANCE only then.
bool R_DrawDistanceWorks();

// What AUTO does now, for the settings page ("" when nothing).
std::string R_AutoNow();

} // namespace engine
