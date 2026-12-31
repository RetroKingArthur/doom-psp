// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
// DESCRIPTION:
//	Gamma correction LUT.
//	Functions to draw patches (by post) directly to screen.
//	Functions to blit a block to the screen.
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/doomtype.h"

#include "core/doomdef.h"

// Needed because we are refering to patches.
#include "render/r_data.h"

namespace engine {


//
// VIDEO
//


// Screen 0 is the screen updated by I_Update screen.
// Screen 1 is an extra buffer.


// The indexed screens (V_Init sets 0-3; the status bar its background, 4).
extern byte* const (&screens)[5];
void V_SetScreen(int index, byte* pixels);


extern const byte gammatable[5][256];


// While one lives, the classic screen's rows are drawn at the frame's top
// or bottom, not its middle (NATIVE's taller frame: the messages at the
// top, the status bar under the view).
enum class V_Rows
{
    Top,
    Bottom,
};
// A point of the classic 320x200 screen, where patches are placed (the
// screen centred across the frame, its rows from TALLSCREENDELTA: V_RowsAt),
// in the frame's pixels. Whatever is drawn in the frame's pixels beside
// patches (buttons, outlines) is placed through these.
inline int V_ClassicX(int x)
{
    return x + WIDESCREENDELTA;
}
// (A page drawn tall: V_TallPage's rows.)
int V_ClassicY(int y);
// The frame's right edge in the classic screen's columns (where text that
// runs on stops).
inline int V_ClassicRight()
{
    return SCREENWIDTH - WIDESCREENDELTA;
}
// The classic screen's top row in the frame when its bottom is the
// frame's (the status bar, a WAD's HUD: at NATIVE's bottom too).
inline int V_ClassicBottomTop()
{
    return SCREENHEIGHT - ORIGHEIGHT;
}
class V_RowsAt
{
public:
    explicit V_RowsAt(V_Rows at) : saved_(TALLSCREENDELTA)
    {
        TALLSCREENDELTA = at == V_Rows::Top ? 0 : V_ClassicBottomTop();
    }
    // (Its top at that row of the frame: ui/hud_layout's places.)
    explicit V_RowsAt(int top) : saved_(TALLSCREENDELTA) { TALLSCREENDELTA = top; }
    ~V_RowsAt() { TALLSCREENDELTA = saved_; }
    V_RowsAt(const V_RowsAt&) = delete;
    V_RowsAt& operator=(const V_RowsAt&) = delete;

private:
    int saved_;
};

// While it lives, the classic screen's column 0 is the frame's column
// `left` (what goes at the frame's left edge, not the classic screen's: the
// messages; ui/hud_layout's places), as V_RowsAt for the rows.
class V_ColumnsAt
{
public:
    explicit V_ColumnsAt(int left) : saved_(WIDESCREENDELTA) { WIDESCREENDELTA = left; }
    ~V_ColumnsAt() { WIDESCREENDELTA = saved_; }
    V_ColumnsAt(const V_ColumnsAt&) = delete;
    V_ColumnsAt& operator=(const V_ColumnsAt&) = delete;

private:
    int saved_;
};

// Allocates buffer screens, call before R_Init.
void V_Init();
// Screens 0-3 made as big as the frame now needs (when NATIVE is first
// shown: what was drawn in them is gone), and the bytes each holds.
void V_FitScreens();
// The same for a frame of width x height to come: grown now (a game's,
// before its zone: else they are made in what the zone leaves, and split it
// when the game ends).
void V_FitScreensFor(int width, int height);
std::size_t V_ScreenBytes();


void V_CopyRect(int srcx, int srcy, int srcscrn, int width, int height, int destx, int desty,
                int destscrn);

void V_DrawPatch(int x, int y, int scrn, patch_t* patch);

// While it lives, the classic screen drawn is a page (the title, the
// intermission, the finale, HELP): at NATIVE, drawn tall, its 200 rows as
// 240 (Doom's pixel shape on square pixels), centred. Patches (V_DrawPatch,
// V_DrawPatchFlipped, V_DrawPatchColumn) follow it; the menus, messages and
// HUD are drawn outside one, sharp.
class V_TallPage
{
public:
    V_TallPage();
    ~V_TallPage();
    V_TallPage(const V_TallPage&) = delete;
    V_TallPage& operator=(const V_TallPage&) = delete;
};
// A whole picture (a page: TITLEPIC, CREDIT, HELP, the end pictures) over
// the whole frame: scaled to cover it, its middle kept and what is over
// cut off, each pixel the nearest (the launcher's backgrounds' way), through
// the patch remap. For pictures alone: what Doom draws over a picture at
// its own places (the intermission's maps, the cast) keeps V_DrawPatch.
void V_DrawPageFilled(const patch_t* patch);

// A picture's column col at the frame's column x, its top the classic
// screen's (drawn tall on a page), as it is (no remap): the bunny's scroll.
void V_DrawPatchColumn(int x, patch_t* patch, int col);

// Palette remap applied to the pixels V_DrawPatch/V_DrawPatchFlipped write
// (nullptr: none). The hardware renderer uses it to keep its transparent
// index out of the HUD.
void V_SetPatchRemap(const byte* remap);
// The remap patches are drawn through now (the identity by default).
const byte* V_PatchRemap();

void V_DrawPatchDirect(int x, int y, int scrn, patch_t* patch);

// V_DrawPatch with each pixel drawn `scale` times as wide and tall (its
// offsets too), clipped to the frame: the small font at the size of the
// menus' pictures.
void V_DrawPatchScaled(int x, int y, int scrn, patch_t* patch, int scale);

// The patch's picture with its top left corner at (left, top) of a screen
// that, drawn at `percent` of its size, is the frame: what lies side by side
// there does in the frame too. Cut at the frame's edges.
void V_DrawPatchPercent(int left, int top, patch_t* patch, int percent);


// Draw a linear block of pixels into the view buffer.
void V_DrawBlock(int x, int y, int scrn, int width, int height, byte* src);

// Reads a linear block of pixels into the view buffer.


void V_MarkRect(int x, int y, int width, int height);

} // namespace engine
