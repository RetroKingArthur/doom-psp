// SPDX-License-Identifier: GPL-2.0-or-later
//
// The project's own pictures: one sprite sheet, art/ui.png, built into the
// program (art/ui.txt names each picture and its place): the PSP's buttons,
// the crosshairs, the loading screen's letters, the launcher's star and
// pencil. Edited as a picture; drawn here into an 8-bit frame, each colour
// the nearest the palette has (as the code that drew them before chose).
//
#pragma once

#include "core/doomtype.h"

#include <climits>
#include <string_view>

namespace engine {

// A picture's place in the sheet.
struct Sprite
{
    int x, y, width, height;
};

// Reads the sheet: once, as the program starts, before anything draws (the
// loading wheel's thread draws its letters from it).
void V_InitSheet();

// The picture `name` names in art/ui.txt ("button.cross"), or null.
const Sprite* V_Sprite(std::string_view name);

// Draws `sprite` with its top left at (x, y) into `frame` (SCREENPITCH a
// row; what falls outside SCREENWIDTH x SCREENHEIGHT, and its clear pixels,
// left out), each colour as the nearest in `playpal` (768 bytes), through
// `remap` (256 entries) if given; only its first `columns` columns.
void V_DrawSprite(byte* frame, int x, int y, const Sprite& sprite, const byte* playpal,
                  const byte* remap = nullptr, int columns = INT_MAX);

// The same for a picture in white and black (letters, crosshairs): its white
// drawn in `white`, its black in `black`, whatever the palette. (Any thread.)
void V_DrawSpriteTinted(byte* frame, int x, int y, const Sprite& sprite, byte white, byte black);

} // namespace engine
