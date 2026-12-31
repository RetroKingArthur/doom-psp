// SPDX-License-Identifier: GPL-2.0-or-later
//
// The project's own pictures: one sprite sheet, art/ui.png, built into the
// program: the PSP's buttons, the crosshairs, the loading screen's letters,
// the launcher's star and pencil. Edited as a picture; art/ui.txt places
// each one, and the build makes every one a constant here
// (art::sprites::buttons::cross: cmake/SpriteHeader.cmake), so a name the
// sheet has not is a build error. Drawn into an 8-bit frame, each colour the
// nearest the palette has (as the code that drew them before chose).
//
#pragma once

#include "core/doomtype.h"

#include <climits>

namespace engine::art {

// A picture's place in the sheet.
struct Sprite
{
    int x, y, width, height;
};

// art::sprites::<group>::<name>, and art::sprites::all.
#include "art_sprites.inc"

// Reads the sheet: once, as the program starts, before anything draws (the
// loading wheel's thread draws its letters from it).
void init();

// Draws `sprite` with its top left at (x, y) into `frame` (SCREENPITCH a
// row; what falls outside SCREENWIDTH x SCREENHEIGHT, and its clear pixels,
// left out), each colour as the nearest in `playpal` (768 bytes), through
// `remap` (256 entries) if given; only its first `columns` columns.
void draw(byte* frame, int x, int y, const Sprite& sprite, const byte* playpal,
          const byte* remap = nullptr, int columns = INT_MAX);

// The same in the UI's units (render/v_ui: the launcher's, a settings
// page's), each pixel a unit.
void drawUi(int x, int y, const Sprite& sprite, const byte* playpal, const byte* remap = nullptr,
            int columns = INT_MAX);

// The same for a picture in white and black (letters, crosshairs): its white
// drawn in `white`, its black in `black`, whatever the palette; each of its
// pixels `scale` x `scale` of the frame's. (Any thread.)
void drawTinted(byte* frame, int x, int y, const Sprite& sprite, byte white, byte black,
                int scale = 1);

} // namespace engine::art
