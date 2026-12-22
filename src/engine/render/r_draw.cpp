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
// $Log:$
//
// DESCRIPTION:
//	The actual span/column drawing functions.
//	Here find the main potential for optimization,
//	 e.g. inline assembly, different algorithms.
//
//-----------------------------------------------------------------------------


#include <algorithm>
#include <cstdint>
#include <cstring>
#include "core/doomdef.h"
#include "core/per_game.h"

#include "sys/i_system.h"
#include "core/z_zone.h"
#include "wad/w_wad.h"

#include "render/r_local.h"

// Needs access to LFB (guess what).
#include "render/v_video.h"

// State.
#include "core/doomstat.h"
#include "render/r_internal.h"

namespace engine {


// ?
constexpr auto MAXWIDTH = 1120;
constexpr auto MAXHEIGHT = 832;

// status bar height at bottom of screen
constexpr auto SBARHEIGHT = 32;

//
// All drawing to the view buffer is accomplished in this file.
// The other refresh files only know about ccordinates,
//  not the architecture of the frame buffer.
// Conveniently, the frame buffer is a linear one,
//  and we need only the base address,
//  and the total size == width*height*depth/8.,
//


static byte* ylookup[MAXHEIGHT];
static int columnofs[MAXWIDTH];

// The software view's own rows (R_ViewBuffer). A column is drawn a byte a
// row, down rows a pitch apart: the next column writes the same cache lines,
// so they must stay. The PSP's data cache (16 KiB, 64-byte lines, 128 sets
// of two) keeps a column's 200 rows only when each row is a whole odd
// number of lines (320: five); WIDE's 432 puts them on half the sets, four
// to a set of two, and every column misses again (WIDE's view drew in 2.5
// times 4:3's time). Such a frame's view is drawn here, in rows of 448
// (seven lines), and copied into it.
constexpr int kViewPitch = 448;
alignas(64) static byte g_viewBuffer[kViewPitch * SCREENHEIGHT];
static bool g_ownRows = false;  // ylookup into g_viewBuffer
static int g_pitch = ORIGWIDTH; // the rows ylookup points into: their pitch
static int g_rows = 0;          // and how many (the view's height)

static bool cacheKeepsColumns(int pitch)
{
    return pitch % 64 == 0 && (pitch / 64) % 2 == 1;
}

// ylookup into the frame, or into the view's own rows.
static void pointRows()
{
    byte* const base = g_ownRows ? g_viewBuffer : screens[0];
    g_pitch = g_ownRows ? kViewPitch : SCREENWIDTH;
    for (int i = 0; i < g_rows; i++)
        ylookup[i] = base + (i + R_View().viewwindowy) * g_pitch;
}

// Color tables for different players,
//  translate a limited part to another
//  (color ramps used for  suit colors).
//


//
// R_DrawColumn
// Source is the top of the column to scale.
//
ColumnDrawState dc;

// just for profiling

//
// A column is a vertical slice/span from a wall texture that,
//  given the DOOM style restrictions on the view orientation,
//  will always have constant z depth.
// Thus a special case loop for very fast rendering can
//  be used. It has also been used with Wolfenstein 3D.
//
void R_DrawColumn()
{
    int count;
    byte* dest;
    fixed_t frac;
    fixed_t fracstep;

    count = dc.yh - dc.yl;
    const int pitch = g_pitch; // (not reread per pixel)

    // Zero length, column does not exceed a pixel.
    if (count < 0)
        return;

#ifdef RANGECHECK
    if ((unsigned)dc.x >= SCREENWIDTH || dc.yl < 0 || dc.yh >= SCREENHEIGHT)
        I_Error("R_DrawColumn: %i to %i at %i", dc.yl, dc.yh, dc.x);
#endif

    // Framebuffer destination address.
    // Use ylookup LUT to avoid multiply with ScreenWidth.
    // Use columnofs LUT for subwindows?
    dest = ylookup[dc.yl] + columnofs[dc.x];

    // Determine scaling,
    //  which is the only mapping to be done.
    fracstep = dc.iscale;
    frac = dc.texturemid + (dc.yl - centery) * fracstep;

    // Inner loop that does the actual texture mapping,
    //  e.g. a DDA-lile scaling.
    // This is as fast as it gets.
    R_DrawColumnRows(frac, fracstep, count, [pitch, &dest](byte texel) {
        // Re-map color indices from the texture column
        //  using a lighting/special effects LUT.
        *dest = dc.colormap[texel];
        dest += pitch;
    });
}


void R_DrawTLColumn()
{
    const int count = dc.yh - dc.yl;
    const int pitch = g_pitch; // (not reread per pixel)
    if (count < 0)
        return;
    byte* dest = ylookup[dc.yl] + columnofs[dc.x];
    const fixed_t fracstep = dc.iscale;
    const fixed_t frac = dc.texturemid + (dc.yl - centery) * fracstep;
    R_DrawColumnRows(frac, fracstep, count, [pitch, &dest](byte texel) {
        *dest = dc.tranmap[(*dest << 8) + dc.colormap[texel]];
        dest += pitch;
    });
}

void R_DrawTLColumnLow()
{
    const int count = dc.yh - dc.yl;
    const int pitch = g_pitch; // (not reread per pixel)
    if (count < 0)
        return;
    const int x = dc.x << 1; // (dc.x stays: see R_DrawColumnLow)
    byte* dest = ylookup[dc.yl] + columnofs[x];
    byte* dest2 = ylookup[dc.yl] + columnofs[x + 1];
    const fixed_t fracstep = dc.iscale;
    const fixed_t frac = dc.texturemid + (dc.yl - centery) * fracstep;
    R_DrawColumnRows(frac, fracstep, count, [pitch, &dest, &dest2](byte texel) {
        const byte c = dc.colormap[texel];
        *dest = dc.tranmap[(*dest << 8) + c];
        *dest2 = dc.tranmap[(*dest2 << 8) + c];
        dest += pitch;
        dest2 += pitch;
    });
}


// UNUSED.
// Loop unrolled.


void R_DrawColumnLow()
{
    int count;
    byte* dest;
    byte* dest2;
    fixed_t frac;
    fixed_t fracstep;

    count = dc.yh - dc.yl;
    const int pitch = g_pitch; // (not reread per pixel)

    // Zero length.
    if (count < 0)
        return;

#ifdef RANGECHECK
    if ((unsigned)dc.x >= SCREENWIDTH || dc.yl < 0 || dc.yh >= SCREENHEIGHT) {
        I_Error("R_DrawColumn: %i to %i at %i", dc.yl, dc.yh, dc.x);
    }
    //	dccount++;
#endif
    // Blocky mode, need to multiply by 2. (dc.x itself stays as it is: the
    // sprites' loops count with it, over a column's every post and on to the
    // next column. The original doubled it here, and a sprite, the weapon
    // too, was drawn as one or two stray columns.)
    const int x = dc.x << 1;

    dest = ylookup[dc.yl] + columnofs[x];
    dest2 = ylookup[dc.yl] + columnofs[x + 1];

    fracstep = dc.iscale;
    frac = dc.texturemid + (dc.yl - centery) * fracstep;

    R_DrawColumnRows(frac, fracstep, count, [pitch, &dest, &dest2](byte texel) {
        *dest2 = *dest = dc.colormap[texel];
        dest += pitch;
        dest2 += pitch;
    });
}


//
// Spectre/Invisibility.
//
constexpr auto FUZZTABLE = 50;
constexpr auto FUZZOFF = 1; // rows: times the pitch


static int fuzzoffset[FUZZTABLE] = {
    FUZZOFF,  -FUZZOFF, FUZZOFF,  -FUZZOFF, FUZZOFF,  FUZZOFF,  -FUZZOFF, FUZZOFF,  FUZZOFF,
    -FUZZOFF, FUZZOFF,  FUZZOFF,  FUZZOFF,  -FUZZOFF, FUZZOFF,  FUZZOFF,  FUZZOFF,  -FUZZOFF,
    -FUZZOFF, -FUZZOFF, -FUZZOFF, FUZZOFF,  -FUZZOFF, -FUZZOFF, FUZZOFF,  FUZZOFF,  FUZZOFF,
    FUZZOFF,  -FUZZOFF, FUZZOFF,  -FUZZOFF, FUZZOFF,  FUZZOFF,  -FUZZOFF, -FUZZOFF, FUZZOFF,
    FUZZOFF,  -FUZZOFF, -FUZZOFF, -FUZZOFF, -FUZZOFF, FUZZOFF,  FUZZOFF,  FUZZOFF,  FUZZOFF,
    -FUZZOFF, FUZZOFF,  FUZZOFF,  -FUZZOFF, FUZZOFF};

static int fuzzpos = 0;


//
// Framebuffer postprocessing.
// Creates a fuzzy image by copying pixels
//  from adjacent ones to left and right.
// Used with an all black colormap, this
//  could create the SHADOW effect,
//  i.e. spectres and invisible players.
//
void R_DrawFuzzColumn()
{
    int count;
    byte* dest;
    fixed_t frac;
    fixed_t fracstep;

    // Adjust borders. Low...
    if (!dc.yl)
        dc.yl = 1;

    // .. and high.
    if (dc.yh == R_View().viewheight - 1)
        dc.yh = R_View().viewheight - 2;

    count = dc.yh - dc.yl;
    const int pitch = g_pitch; // (not reread per pixel)

    // Zero length.
    if (count < 0)
        return;


#ifdef RANGECHECK
    if ((unsigned)dc.x >= SCREENWIDTH || dc.yl < 0 || dc.yh >= SCREENHEIGHT) {
        I_Error("R_DrawFuzzColumn: %i to %i at %i", dc.yl, dc.yh, dc.x);
    }
#endif


    // Keep till detailshift bug in blocky mode fixed,
    //  or blocky mode removed.
    /* WATCOM code 
    if (detailshift)
    {
	if (dc.x & 1)
	{
	    outpw (GC_INDEX,GC_READMAP+(2<<8) ); 
	    outp (SC_INDEX+1,12); 
	}
	else
	{
	    outpw (GC_INDEX,GC_READMAP); 
	    outp (SC_INDEX+1,3); 
	}
	dest = destview + dc.yl*80 + (dc.x>>1); 
    }
    else
    {
	outpw (GC_INDEX,GC_READMAP+((dc.x&3)<<8) ); 
	outp (SC_INDEX+1,1<<(dc.x&3)); 
	dest = destview + dc.yl*80 + (dc.x>>2); 
    }*/


    // Does not work with blocky mode.
    dest = ylookup[dc.yl] + columnofs[dc.x];

    // Looks familiar.
    fracstep = dc.iscale;
    frac = dc.texturemid + (dc.yl - centery) * fracstep;

    // Looks like an attempt at dithering,
    //  using the colormap #6 (of 0-31, a bit
    //  brighter than average).
    do {
        // Lookup framebuffer, and retrieve
        //  a pixel that is either one column
        //  left or right of the current one.
        // Add index from colormap to index.
        *dest = R_Data().colormaps[6 * 256 + dest[fuzzoffset[fuzzpos] * pitch]];

        // Clamp table lookup index.
        if (++fuzzpos == FUZZTABLE)
            fuzzpos = 0;

        dest += pitch;

        frac += fracstep;
    } while (count--);
}

// Low detail: both of the column's pixels.
void R_DrawFuzzColumnLow()
{
    const int x = dc.x;
    for (int side = 0; side < 2; ++side) {
        dc.x = (x << 1) + side;
        R_DrawFuzzColumn();
    }
    dc.x = x;
}


void R_DrawShadeColumn(byte index)
{
    if (dc.yl > dc.yh)
        return;
#ifdef RANGECHECK
    if ((unsigned)dc.x >= SCREENWIDTH || dc.yl < 0 || dc.yh >= SCREENHEIGHT)
        I_Error("R_DrawShadeColumn: %i to %i at %i", dc.yl, dc.yh, dc.x);
#endif
    const int wide = 1 << detailshift; // (low detail: two pixels a column)
    byte* dest = ylookup[dc.yl] + columnofs[dc.x << detailshift];
    const int pitch = g_pitch;
    for (int count = dc.yh - dc.yl; count >= 0; --count) {
        std::fill_n(dest, wide, index);
        dest += pitch;
    }
}


//
// R_DrawTranslatedColumn
// Used to draw player sprites
//  with the green colorramp mapped to others.
// Could be used with different translation
//  tables, e.g. the lighter colored version
//  of the BaronOfHell, the HellKnight, uses
//  identical sprites, kinda brightened up.
//
byte* translationtables;

void R_DrawTranslatedColumn()
{
    int count;
    byte* dest;
    fixed_t frac;
    fixed_t fracstep;

    count = dc.yh - dc.yl;
    const int pitch = g_pitch; // (not reread per pixel)
    if (count < 0)
        return;

#ifdef RANGECHECK
    if ((unsigned)dc.x >= SCREENWIDTH || dc.yl < 0 || dc.yh >= SCREENHEIGHT) {
        I_Error("R_DrawColumn: %i to %i at %i", dc.yl, dc.yh, dc.x);
    }

#endif


    // WATCOM VGA specific.
    /* Keep for fixing.
    if (detailshift)
    {
	if (dc.x & 1)
	    outp (SC_INDEX+1,12); 
	else
	    outp (SC_INDEX+1,3);
	
	dest = destview + dc.yl*80 + (dc.x>>1); 
    }
    else
    {
	outp (SC_INDEX+1,1<<(dc.x&3)); 

	dest = destview + dc.yl*80 + (dc.x>>2); 
    }*/


    // FIXME. As above.
    dest = ylookup[dc.yl] + columnofs[dc.x];

    // Looks familiar.
    fracstep = dc.iscale;
    frac = dc.texturemid + (dc.yl - centery) * fracstep;

    // Here we do an additional index re-mapping.
    do {
        // Translation tables are used
        //  to map certain colorramps to other ones,
        //  used with PLAY sprites.
        // Thus the "green" ramp of the player 0 sprite
        //  is mapped to gray, red, black/indigo.
        *dest = dc.colormap[dc.translation[dc.source[frac >> FRACBITS]]];
        dest += pitch;

        frac += fracstep;
    } while (count--);
}

// Low detail: both of the column's pixels.
void R_DrawTranslatedColumnLow()
{
    const int x = dc.x;
    for (int side = 0; side < 2; ++side) {
        dc.x = (x << 1) + side;
        R_DrawTranslatedColumn();
    }
    dc.x = x;
}


//
// R_InitTranslationTables
// Creates the translation tables to map
//  the green color ramp to gray, brown, red.
// Assumes a given structure of the PLAYPAL.
// Could be read from a lump instead.
//
static void R_InitBloodTranslations();

void R_InitTranslationTables()
{
    int i;

    translationtables = Z_NewArray<byte>(256 * 3 + 255, PU_STATIC);
    translationtables = reinterpret_cast<byte*>(
        (reinterpret_cast<std::uintptr_t>(translationtables) + 255) & ~std::uintptr_t{255});

    // translate just the 16 green colors
    for (i = 0; i < 256; i++) {
        if (i >= 0x70 && i <= 0x7f) {
            // map green ramp to gray, brown, red
            translationtables[i] = 0x60 + (i & 0xf);
            translationtables[i + 256] = 0x40 + (i & 0xf);
            translationtables[i + 512] = 0x20 + (i & 0xf);
        } else {
            // Keep all other colors as is.
            translationtables[i] = translationtables[i + 256] = translationtables[i + 512] = i;
        }
    }
    R_InitBloodTranslations();
}

namespace {

// Blood colors 1-8: the WAD's own remap if it has one (DSDA-Doom's lumps,
// 256 bytes each), else made here from the palette: its reds (what blood
// is drawn in) moved to the colour, brightness kept; the rest as they are.
struct BloodColor
{
    const char* lump;
    int dark[3], bright[3]; // the colour's ramp, RGB
};
constexpr BloodColor kBloodColors[8] = {
    {"CRGRAY", {0, 0, 0}, {200, 200, 200}},     {"CRGREEN", {0, 0, 0}, {100, 255, 90}},
    {"CRBLUE2", {0, 0, 0}, {90, 90, 255}},      {"CRYELLOW", {0, 0, 0}, {255, 255, 60}},
    {"CRBLACK", {0, 0, 0}, {70, 70, 70}},       {"CRPURPLE", {0, 0, 0}, {200, 60, 255}},
    {"CRWHITE", {90, 90, 90}, {255, 255, 255}}, {"CRORANGE", {0, 0, 0}, {255, 140, 30}},
};
byte g_bloodTables[8][256];

} // namespace

static void R_InitBloodTranslations()
{
    const byte* palette = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    auto nearest = [palette](int r, int g, int b) {
        int best = 0;
        int bestDistance = 1 << 30;
        for (int i = 0; i < 256; ++i) {
            const int dr = palette[i * 3] - r, dg = palette[i * 3 + 1] - g,
                      db = palette[i * 3 + 2] - b;
            const int distance = dr * dr + dg * dg + db * db;
            if (distance < bestDistance) {
                bestDistance = distance;
                best = i;
            }
        }
        return best;
    };
    for (int c = 0; c < 8; ++c) {
        byte* table = g_bloodTables[c];
        const int lump = W_CheckNumForName(kBloodColors[c].lump);
        if (lump >= 0 && W_LumpLength(lump) == 256) {
            W_ReadLumpPart(lump, 0, 256, table);
            continue;
        }
        for (int i = 0; i < 256; ++i) {
            const int r = palette[i * 3], g = palette[i * 3 + 1], b = palette[i * 3 + 2];
            const bool red = r > g + g / 2 + 8 && r > b + b / 2 + 8;
            if (!red) {
                table[i] = static_cast<byte>(i);
                continue;
            }
            // Its brightness along the colour's ramp; a pale red (some
            // green and blue in it) paler there too.
            const BloodColor& to = kBloodColors[c];
            const int pale = std::max(g, b);
            int rgb[3];
            for (int k = 0; k < 3; ++k) {
                const int along = to.dark[k] + (to.bright[k] - to.dark[k]) * r / 255;
                rgb[k] = along + (255 - along) * pale / 255;
            }
            table[i] = static_cast<byte>(nearest(rgb[0], rgb[1], rgb[2]));
        }
    }
}

const byte* R_ThingTranslation(const mobj_t* thing)
{
    if (thing->flags & MF_TRANSLATION)
        return translationtables + (((thing->flags & MF_TRANSLATION) >> MF_TRANSSHIFT) - 1) * 256;
    if (thing->bloodcolor >= 1 && thing->bloodcolor <= 8)
        return g_bloodTables[thing->bloodcolor - 1];
    return thing->info->translation;
}


//
// R_DrawSpan
// With DOOM style restrictions on view orientation,
//  the floors and ceilings consist of horizontal slices
//  or spans with constant z depth.
// However, rotation around the world z axis is possible,
//  thus this mapping, while simpler and faster than
//  perspective correct texture mapping, has to traverse
//  the texture at an angle in all but a few cases.
// In consequence, flats are not stored by column (like walls),
//  and the inner loop has to step in texture space u and v.
//
SpanDrawState span;

// just for profiling


//
// Draws the actual span.
void R_DrawSpan()
{
    fixed_t xfrac;
    fixed_t yfrac;
    byte* dest;
    int count;
    int spot;

#ifdef RANGECHECK
    if (span.x2 < span.x1 || span.x1 < 0 || span.x2 >= SCREENWIDTH ||
        (unsigned)span.y > SCREENHEIGHT) {
        I_Error("R_DrawSpan: %i to %i at %i", span.x1, span.x2, span.y);
    }
//	dscount++;
#endif


    xfrac = span.xfrac;
    yfrac = span.yfrac;

    dest = ylookup[span.y] + columnofs[span.x1];

    // We do not check for zero spans here?
    count = span.x2 - span.x1;

    do {
        // Current texture index in u,v.
        spot = ((yfrac >> (16 - 6)) & (63 * 64)) + ((xfrac >> 16) & 63);

        // Lookup pixel from flat texture tile,
        //  re-index using light/colormap.
        *dest++ = span.colormap[span.source[spot]];

        // Next step in u,v.
        xfrac += span.xstep;
        yfrac += span.ystep;

    } while (count--);
}


// UNUSED.
// Loop unrolled by 4.


//
// Again..
//
void R_DrawSpanLow()
{
    fixed_t xfrac;
    fixed_t yfrac;
    byte* dest;
    int count;
    int spot;

#ifdef RANGECHECK
    if (span.x2 < span.x1 || span.x1 < 0 || span.x2 >= SCREENWIDTH ||
        (unsigned)span.y > SCREENHEIGHT) {
        I_Error("R_DrawSpan: %i to %i at %i", span.x1, span.x2, span.y);
    }
//	dscount++;
#endif

    xfrac = span.xfrac;
    yfrac = span.yfrac;

    // Blocky mode, need to multiply by 2. (The count is not: each step
    // draws two pixels. The original doubled it too, and a floor ran on to
    // twice its width, over what was beside it.)
    dest = ylookup[span.y] + columnofs[span.x1 << 1];

    count = span.x2 - span.x1;
    do {
        spot = ((yfrac >> (16 - 6)) & (63 * 64)) + ((xfrac >> 16) & 63);
        // Lowres/blocky mode does it twice,
        //  while scale is adjusted appropriately.
        *dest++ = span.colormap[span.source[spot]];
        *dest++ = span.colormap[span.source[spot]];

        xfrac += span.xstep;
        yfrac += span.ystep;

    } while (count--);
}

//
// R_InitBuffer
// Creats lookup tables that avoid
//  multiplies and other hazzles
//  for getting the framebuffer address
//  of a pixel to draw.
//
void R_InitBuffer(int width, int height)
{
    int i;

    // Handle resize,
    //  e.g. smaller view windows
    //  with border and/or status bar.
    R_EditView().viewwindowx = (SCREENWIDTH - width) >> 1;

    // Column offset. For windows.
    for (i = 0; i < width; i++)
        columnofs[i] = R_View().viewwindowx + i;

    // Samw with base row offset.
    if (width == SCREENWIDTH)
        R_EditView().viewwindowy = 0;
    else
        R_EditView().viewwindowy = (SCREENHEIGHT - SBARHEIGHT - height) >> 1;

    // Preclaculate all row offsets.
    g_rows = height;
    pointRows();
}

bool R_ViewBuffer(bool software)
{
    const bool own = software && !cacheKeepsColumns(SCREENWIDTH);
    if (own != g_ownRows) {
        g_ownRows = own;
        pointRows();
    }
    if (own) {
        // What the frame's view window holds now, as the view starts on it
        // (a spot nothing draws keeps it, as it would in the frame).
        const auto& view = R_View();
        for (int y = view.viewwindowy; y < view.viewwindowy + view.viewheight; ++y)
            std::memcpy(g_viewBuffer + y * kViewPitch + view.viewwindowx,
                        screens[0] + y * SCREENWIDTH + view.viewwindowx,
                        static_cast<std::size_t>(view.scaledviewwidth));
    }
    return own;
}

void R_CopyViewBuffer()
{
    const auto& view = R_View();
    for (int y = view.viewwindowy; y < view.viewwindowy + view.viewheight; ++y)
        std::memcpy(screens[0] + y * SCREENWIDTH + view.viewwindowx,
                    g_viewBuffer + y * kViewPitch + view.viewwindowx,
                    static_cast<std::size_t>(view.scaledviewwidth));
}


//
// R_FillBackScreen
// Fills the back screen with a pattern
//  for variable screen sizes
// Also draws a beveled edge.
//
void R_TileBorderFlat(byte* dest, int rows)
{
    // DOOM's border flat, or DOOM II's.
    const char* name = D_Game().gamemode == commercial ? "GRNROCK" : "FLOOR7_2";
    const byte* src = W_CacheLumpNameAs<byte>(name, PU_CACHE);
    // As patches are (the hardware renderer keeps its reserved indices out
    // of the frame drawn over the scene).
    const byte* remap = V_PatchRemap();
    for (int y = 0; y < rows; y++) {
        const byte* row = src + ((y & 63) << 6);
        for (int x = 0; x < SCREENWIDTH; x++)
            *dest++ = remap[row[x & 63]];
    }
}

void R_FillBackScreen()
{
    int x;
    int y;
    patch_t* patch;

    if (R_View().scaledviewwidth == SCREENWIDTH)
        return;

    R_TileBorderFlat(screens[1], SCREENHEIGHT - SBARHEIGHT);

    // The view window is in the frame's columns, patches in the classic
    // screen's (centred in a wider frame).
    auto draw = [](int px, int py, patch_t* p) { V_DrawPatch(px - WIDESCREENDELTA, py, 1, p); };
    const int left = R_View().viewwindowx;
    const int right = left + R_View().scaledviewwidth;
    const int top = R_View().viewwindowy;
    const int bottom = top + R_View().viewheight;

    patch = W_CacheLumpNameAs<patch_t>("brdr_t", PU_CACHE);
    for (x = 0; x < R_View().scaledviewwidth; x += 8)
        draw(left + x, top - 8, patch);
    patch = W_CacheLumpNameAs<patch_t>("brdr_b", PU_CACHE);
    for (x = 0; x < R_View().scaledviewwidth; x += 8)
        draw(left + x, bottom, patch);
    patch = W_CacheLumpNameAs<patch_t>("brdr_l", PU_CACHE);
    for (y = 0; y < R_View().viewheight; y += 8)
        draw(left - 8, top + y, patch);
    patch = W_CacheLumpNameAs<patch_t>("brdr_r", PU_CACHE);
    for (y = 0; y < R_View().viewheight; y += 8)
        draw(right, top + y, patch);

    // Draw beveled edge.
    draw(left - 8, top - 8, W_CacheLumpNameAs<patch_t>("brdr_tl", PU_CACHE));
    draw(right, top - 8, W_CacheLumpNameAs<patch_t>("brdr_tr", PU_CACHE));
    draw(left - 8, bottom, W_CacheLumpNameAs<patch_t>("brdr_bl", PU_CACHE));
    draw(right, bottom, W_CacheLumpNameAs<patch_t>("brdr_br", PU_CACHE));
}


//
// Copy a screen buffer.
//
void R_VideoErase(unsigned ofs, int count)
{
    // LFB copy.
    // This might not be a good idea if memcpy
    //  is not optiomal, e.g. byte by byte on
    //  a 32bit CPU, as GNU GCC/Linux libc did
    //  at one point.
    memcpy(screens[0] + ofs, screens[1] + ofs, count);
}


//
// R_DrawViewBorder
// Draws the border around the view
//  for different size windows?
//

void R_DrawViewBorder()
{
    int top;
    int side;
    int ofs;
    int i;

    if (R_View().scaledviewwidth == SCREENWIDTH)
        return;

    top = ((SCREENHEIGHT - SBARHEIGHT) - R_View().viewheight) / 2;
    side = (SCREENWIDTH - R_View().scaledviewwidth) / 2;

    // copy top and one line of left side
    R_VideoErase(0, top * SCREENWIDTH + side);

    // copy one line of right side and bottom
    ofs = (R_View().viewheight + top) * SCREENWIDTH - side;
    R_VideoErase(ofs, top * SCREENWIDTH + side);

    // copy sides using wraparound
    ofs = top * SCREENWIDTH + SCREENWIDTH - side;
    side <<= 1;

    for (i = 1; i < R_View().viewheight; i++) {
        R_VideoErase(ofs, side);
        ofs += SCREENWIDTH;
    }

    // ?
    V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT - SBARHEIGHT);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_bloodTables, translationtables, dc, span, fuzzpos, ylookup, columnofs, g_ownRows,
         g_pitch, g_rows);

} // namespace engine
