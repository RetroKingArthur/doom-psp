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
//  State shared between the files of the software renderer only: frame
//  scratch (clip arrays, the BSP walk's current line and sectors, draw
//  segments), projection and lighting tables, and the column and span
//  drawers. Include it from render/ only; the rest of the engine uses the
//  renderer through r_local.h and r_state.h.
//
//-----------------------------------------------------------------------------

#pragma once

#include "render/r_local.h"
#include "render/r_state.h"
#include "render/r_sky.h"

namespace engine {

// r_things.cpp
extern short negonearray[MAXSCREENWIDTH];
extern short screenheightarray[MAXSCREENWIDTH];
extern short* mfloorclip;
extern short* mceilingclip;
extern fixed_t spryscale;
extern fixed_t sprtopscreen;
extern fixed_t pspritescale;
extern fixed_t pspriteiscale;
extern fixed_t pspriteyscale; // (its rows': SQUAREPIXELS's 1.2 times)
extern fixed_t pspriteyiscale;

// r_segs.cpp
extern lighttable_t** walllights;

// r_main.cpp: GRAPHICS: DRAW DISTANCE (render/r_distance) as this renderer
// draws it this frame: the walk stops at fadeFar (R_BoxBeyondDistance),
// the light darkens to the darkest colour map from fadeNear (R_FadeLight)
// on; fadeFar 0: all of it, as Doom (nothing asked of either).
struct ViewDistance
{
    fixed_t fadeNear = 0;
    fixed_t fadeFar = 0;
    float cut2 = 0; // fadeFar squared, in map units
};
extern ViewDistance viewdistance;
// A node's box lies wholly farther from the eye than the view goes.
bool R_BoxBeyondDistance(const fixed_t* box);
// `lit` (a row of the colour maps) at `depth` (ahead of the eye): darker
// from fadeNear, the darkest at fadeFar.
lighttable_t* R_FadeLight(lighttable_t* lit, fixed_t depth);

// r_draw.cpp
extern ColumnDrawState dc;
extern SpanDrawState span;
extern byte* translationtables;

// Fills one column: dest steps one screen row at a time, frac through the
// texture. Rows wrap at the texture's real height when it is shorter than
// 128 (vanilla always wrapped at 128, so the rows past a short texture's
// height read memory beyond the column -- the "tutti-frutti" effect, which
// differs between machines). Taller textures keep vanilla's & 127.
template <typename Plot>
inline void R_DrawColumnRows(fixed_t frac, fixed_t fracstep, int count, Plot plot)
{
    const int height = dc.texheight;
    // (Read once: a byte written to the frame may be anything to the
    // compiler, dc's fields too, and they were read again each pixel.)
    const byte* const source = dc.source;
    if (height <= 0 || height >= 128 || (height & (height - 1)) == 0) {
        const int mask = (height > 0 && height < 128) ? height - 1 : 127;
        do {
            plot(source[(frac >> FRACBITS) & mask]);
            frac += fracstep;
        } while (count--);
        return;
    }

    const fixed_t wrap = height << FRACBITS;
    frac %= wrap;
    if (frac < 0)
        frac += wrap;
    do {
        plot(source[frac >> FRACBITS]);
        frac += fracstep;
        while (frac >= wrap)
            frac -= wrap;
    } while (count--);
}

// r_state.cpp
extern fixed_t* spritewidth;
extern fixed_t* spriteoffset;
extern fixed_t* spritetopoffset;
extern int firstflat;
extern int lastspritelump;
extern int numsprites;
extern angle_t clipangle;
extern int viewangletox[FINEANGLES / 2];
extern angle_t xtoviewangle[MAXSCREENWIDTH + 1];
extern fixed_t rw_distance;
extern angle_t rw_normalangle;
extern int rw_angle1;
extern int sscount;
extern visplane_t* floorplane;
extern visplane_t* ceilingplane;

// r_bsp.cpp
extern seg_t* curline;
extern side_t* sidedef;
extern line_t* linedef;
extern sector_t* frontsector;
extern sector_t* backsector;
extern boolean skymap;
extern drawseg_t* drawsegs; // R_DrawSegCapacity() of them
extern drawseg_t* ds_p;
int R_DrawSegCapacity();
// Doubles the drawsegs (Boom maps: the original games drop walls past
// MAXDRAWSEGS); pointers into them move.
void R_GrowDrawSegs();
// Room for `count` more openings in one piece from lastopening (a chunk
// of their own when the one in use is full; none moved).
void R_ReserveOpenings(std::size_t count);
extern lighttable_t** hscalelight;
extern lighttable_t** vscalelight;
extern lighttable_t** dscalelight;

// r_plane.cpp
extern short* lastopening;
extern short floorclip[MAXSCREENWIDTH];
extern short ceilingclip[MAXSCREENWIDTH];
extern fixed_t yslope[MAXSCREENHEIGHT];
extern fixed_t distscale[MAXSCREENWIDTH];

// r_main.cpp
extern int centery;
extern fixed_t centerxfrac;
extern fixed_t centeryfrac;
extern lighttable_t* scalelight[LIGHTLEVELS][MAXLIGHTSCALE];
extern lighttable_t* zlight[LIGHTLEVELS][MAXLIGHTZ];
extern int detailshift;
extern void (*colfunc)();
extern void (*basecolfunc)();
extern void (*fuzzcolfunc)();
extern void (*transcolfunc)();
extern void (*spanfunc)();

// r_sky.cpp
extern int skytexturemid;

} // namespace engine
