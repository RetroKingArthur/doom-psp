// SPDX-License-Identifier: GPL-2.0-or-later
//
// The HUD: what is drawn over or under the view, which of them is shown, and
// where, decided in one place for every frame (4:3, WIDE, FULL, NATIVE) and
// every HUD. Each piece asks here (the status bar, the full-screen HUD ours
// or a WAD's, the weapon choice, the minimap) rather than keeping places of
// its own.
//
#pragma once

#include <vector>

namespace engine {

// The HUD setting's choices (screenblocks, hud_style).
enum class HudKind
{
    StatusBar, // under the view: Doom's, or the WAD's own (SBARDEF)
    Corners,   // over the view, ours: the data in the corners
    Line,      // ours: the data in a line
    None,      // only the weapon
    Wads,      // the WAD's own full-screen HUD (SBARDEF)
};

// As set; THE WAD'S only while the game has one (else CORNERS).
HudKind HUD_Kind();
// The HUD row's choices, in turn: THE WAD'S last, while the game has one or
// it is set (the launcher, no game loaded, keeps it so).
std::vector<HudKind> HUD_Choices();
// The settings for one (screenblocks, hud_style), set.
void HUD_Choose(HudKind kind);
// Whether SIZE and FACE are its (ours, over the view).
bool HUD_IsOurs(HudKind kind);

// Where things go on the frame shown now.
struct HudPlaces
{
    int width = 0, height = 0; // the frame's
    int margin = 0;            // from its edges
    // The classic screen (art made for 320x200), its top row in the frame
    // when its bottom is the frame's bottom (the status bar, a WAD's HUD).
    int classicBottomTop = 0;
    // The top row of what is shown at the frame's bottom (the status bar,
    // the data over the view), or its bottom less the margin if nothing.
    int dataTop = 0;
    // The first row under the messages at the frame's top.
    int underMessages = 0;
    // The left of the messages, the chat line and the automap's title: the
    // frame's edge, as Doom's at 4:3 (not the classic screen's, centred).
    int textLeft = 0;
};
HudPlaces HUD_Places();

} // namespace engine
