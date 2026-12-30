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
//	System specific interface stuff.
//
//-----------------------------------------------------------------------------


#pragma once

namespace engine {

// Inputs of the column drawers (colfunc): which screen column to fill,
// from which texture column, and how.
struct ColumnDrawState
{
    lighttable_t* colormap;
    int x;  // screen column
    int yl; // first and last screen row
    int yh;
    fixed_t iscale; // texture step per screen row
    fixed_t texturemid;
    byte* source;        // first pixel of the texture column
    byte* translation;   // player colour translation (R_DrawTranslatedColumn)
    int texheight;       // wall/sky texture height in rows; 0 for sprite posts
    const byte* tranmap; // R_DrawTLColumn: [behind * 256 + texel]
};


// The span blitting interface.
// Hook in assembler or system specific BLT
//  here.
void R_DrawColumn();
void R_DrawColumnLow();

// The Spectre/Invisibility effect.
void R_DrawFuzzColumn();
void R_DrawFuzzColumnLow();
// The hardware renderer's partial invisibility: the column is filled with
// `index`, which the display draws as see-through black over the scene.
void R_DrawShadeColumn(byte index);

// Draw with color translation tables,
//  for player sprite rendering,
//  Green/Red/Blue/Indigo shirts.
void R_DrawTranslatedColumn();
void R_DrawTranslatedColumnLow();

// Translucent (Boom's middle textures, line 260): blended with what is
// behind through dc.tranmap.
void R_DrawTLColumn();
void R_DrawTLColumnLow();

void R_VideoErase(unsigned ofs, int count);

// Inputs of the span drawer (spanfunc): one horizontal run of a floor or
// ceiling, stepping through a 64x64 flat in texture space.
struct SpanDrawState
{
    int y;  // screen row
    int x1; // first and last screen column
    int x2;
    lighttable_t* colormap;
    fixed_t xfrac; // texture position and per-pixel step
    fixed_t yfrac;
    fixed_t xstep;
    fixed_t ystep;
    byte* source; // start of the 64*64 flat
};


// Span blitting for rows, floor/ceiling.
// No Sepctre effect needed.
void R_DrawSpan();

// Low resolution mode, 160x200?
void R_DrawSpanLow();


void R_InitBuffer(int width, int height);

// The status bar's rows at the frame's bottom.
constexpr int SBARHEIGHT = 32;

// Where the software view is drawn: the frame, or (VIEWSCALE above 1) a
// view layer of its own, VIEWSCALE times the frame each way.
struct ViewBuffer
{
    byte* pixels = nullptr;
    int width = 0, height = 0, pitch = 0;
};
// Made for the frame and VIEWSCALE now (R_ExecuteSetViewSize).
void R_SetViewBuffer();
const ViewBuffer& R_ViewBuffer();


// Initialize color translation tables,
//  for player rendering etc.
void R_InitTranslationTables();
// The colours a thing is drawn in, remapped (256 entries), or null: as its
// sprite has them. A player's colours, blood's (DSDA-Doom's Blood color),
// or an ID24 thing's translation. Both renderers draw things through it.
const byte* R_ThingTranslation(const mobj_t* thing);


// Rendering function.
void R_FillBackScreen();

// Tiles the border flat (DOOM's or DOOM II's) over `rows` full rows of a
// screen buffer, from dest.
void R_TileBorderFlat(byte* dest, int rows);

// If the view size is not full screen, draws a border around it.
void R_DrawViewBorder();

} // namespace engine
