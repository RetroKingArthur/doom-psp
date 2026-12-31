// SPDX-License-Identifier: GPL-2.0-or-later
//
// The UI's drawing: the launcher's screens and the settings pages, laid out
// in units, each unit a square of the frame's pixels (the UI's scale, a
// whole number: its art as sharp on any screen). The scale is the most
// whole times the room the UI is laid out for (kUiRoomWidth x
// kUiRoomHeight units) fits the frame; whatever is left over is more room
// in units (a bigger screen shows more, not bigger pixels). The game's own
// graphics (its status bar, HUD, menus, the view) are not the UI's: they
// keep their own scale.
//
// While a V_UiOn lives, what the UI draws (through these, and the shared
// helpers: v_buttons, v_tabs, v_footer, ui/v_rows, ui/v_popup) is in units;
// otherwise in the frame's pixels (scale 1, the frame's size), as Doom draws.
//
#pragma once

#include "core/doomtype.h"

namespace engine {

// The least room the UI is laid out for, in units (its screens were made
// for it). Not a screen's size: any screen gets a whole-number scale of it
// and the room left over.
constexpr int kUiRoomWidth = 480;
constexpr int kUiRoomHeight = 272;

// The UI on a frame of width x height pixels: its scale, its room in units,
// and where its unit (0, 0) is in the frame (the pixels a whole number of
// units leaves over, shared out round it).
struct V_UiRoom
{
    int scale = 1;
    int width = 0, height = 0; // in units
    int left = 0, top = 0;     // in the frame's pixels
};
V_UiRoom V_UiFor(int frameWidth, int frameHeight);

// While one lives, the UI is drawn in units on the frame (screens[0], as
// big as it is now: a frame made again is followed).
class V_UiOn
{
public:
    V_UiOn();
    ~V_UiOn();
    V_UiOn(const V_UiOn&) = delete;
    V_UiOn& operator=(const V_UiOn&) = delete;
};

// The UI's room now (V_UiOn's; else the frame's pixels), for what draws a
// lot of units at once (a picture).
const V_UiRoom& V_UiNow();
// A V_UiOn lives (the launcher's screens: its frame and their places).
bool V_UiActive();
// Its scale and room.
int V_UiScale();
int V_UiWidth();
int V_UiHeight();

// A WAD patch (a letter of a font, a graphic) at (x, y) in units, its
// offsets as Doom's (left and top of its origin), each pixel through
// `remap` (null: as it is): the UI's text drawn at its scale.
struct patch_t;
void V_UiPatch(int x, int y, const patch_t* patch, const byte* remap = nullptr);

// A unit at (x, y) in `colour`; what is outside the room left out.
void V_UiPut(int x, int y, byte colour);
// A rectangle of units, clipped to the room.
void V_UiFill(int x, int y, int width, int height, byte colour);
// Each pixel of a rectangle of units through `map` (darkened, tinted).
void V_UiRemap(int x, int y, int width, int height, const byte* map);
// The colour of the unit at (x, y) (its top-left pixel); 0 outside.
byte V_UiAt(int x, int y);

} // namespace engine
