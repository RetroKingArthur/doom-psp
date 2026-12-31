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
#include "render/r_hw.h"

#include <vector>

namespace engine {


//
// All drawing to the view buffer is accomplished in this file.
// The other refresh files only know about ccordinates,
//  not the architecture of the frame buffer.
// Conveniently, the frame buffer is a linear one,
//  and we need only the base address,
//  and the total size == width*height*depth/8.,
//


// (As big as the view can be: the platform's, core/doomdef.h.)
static byte* ylookup[MAXVIEWHEIGHT];
static int columnofs[MAXVIEWWIDTH];

// Where the view is drawn (R_SetViewBuffer): the frame, or a view layer.
static ViewBuffer g_viewBuffer;

// Its rows' pitch: the frame's as it is now at VIEWSCALE 1 (as Doom read
// it, though the frame may have changed since the view was set up), else
// the layer's.
static inline int viewPitch()
{
    return VIEWSCALE > 1 ? g_viewBuffer.pitch : SCREENPITCH;
}
// A view layer's pixels (none while the view is drawn in the frame).
static std::vector<byte> g_viewLayer;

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
    const int pitch = viewPitch(); // (not reread per pixel)

    // Zero length, column does not exceed a pixel.
    if (count < 0)
        return;

#ifdef RANGECHECK
    if ((unsigned)dc.x >= R_ViewBuffer().width || dc.yl < 0 || dc.yh >= R_ViewBuffer().height)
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
    const byte* const colormap = dc.colormap; // (read once: see R_DrawColumnRows)
    const int height = dc.texheight;
    if (height <= 0 || height >= 128 || (height & (height - 1)) == 0) {
        // (R_DrawColumnRows' wrapping, four pixels a step: their four
        // colours first, then the four stores, so the loads need not wait
        // on the stores before them; the same pixels.)
        const byte* const source = dc.source;
        const int mask = (height > 0 && height < 128) ? height - 1 : 127;
        int left = count + 1;
        for (; left >= 4; left -= 4) {
            const byte c0 = colormap[source[(frac >> FRACBITS) & mask]];
            const byte c1 = colormap[source[((frac + fracstep) >> FRACBITS) & mask]];
            const byte c2 = colormap[source[((frac + 2 * fracstep) >> FRACBITS) & mask]];
            const byte c3 = colormap[source[((frac + 3 * fracstep) >> FRACBITS) & mask]];
            frac += 4 * fracstep;
            dest[0] = c0;
            dest[pitch] = c1;
            dest[2 * pitch] = c2;
            dest[3 * pitch] = c3;
            dest += 4 * pitch;
        }
        for (; left > 0; --left) {
            *dest = colormap[source[(frac >> FRACBITS) & mask]];
            frac += fracstep;
            dest += pitch;
        }
        return;
    }
    R_DrawColumnRows(frac, fracstep, count, [pitch, colormap, &dest](byte texel) {
        // Re-map color indices from the texture column
        //  using a lighting/special effects LUT.
        *dest = colormap[texel];
        dest += pitch;
    });
}


void R_DrawTLColumn()
{
    const int count = dc.yh - dc.yl;
    const int pitch = viewPitch(); // (not reread per pixel)
    if (count < 0)
        return;
    byte* dest = ylookup[dc.yl] + columnofs[dc.x];
    const fixed_t fracstep = dc.iscale;
    const fixed_t frac = dc.texturemid + (dc.yl - centery) * fracstep;
    const byte* const colormap = dc.colormap;
    const byte* const tranmap = dc.tranmap;
    R_DrawColumnRows(frac, fracstep, count, [pitch, colormap, tranmap, &dest](byte texel) {
        *dest = tranmap[(*dest << 8) + colormap[texel]];
        dest += pitch;
    });
}

void R_DrawTLColumnLow()
{
    const int count = dc.yh - dc.yl;
    const int pitch = viewPitch(); // (not reread per pixel)
    if (count < 0)
        return;
    const int x = dc.x << 1; // (dc.x stays: see R_DrawColumnLow)
    byte* dest = ylookup[dc.yl] + columnofs[x];
    byte* dest2 = ylookup[dc.yl] + columnofs[x + 1];
    const fixed_t fracstep = dc.iscale;
    const fixed_t frac = dc.texturemid + (dc.yl - centery) * fracstep;
    const byte* const colormap = dc.colormap;
    const byte* const tranmap = dc.tranmap;
    R_DrawColumnRows(frac, fracstep, count, [pitch, colormap, tranmap, &dest, &dest2](byte texel) {
        const byte c = colormap[texel];
        *dest = tranmap[(*dest << 8) + c];
        *dest2 = tranmap[(*dest2 << 8) + c];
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
    const int pitch = viewPitch(); // (not reread per pixel)

    // Zero length.
    if (count < 0)
        return;

#ifdef RANGECHECK
    if ((unsigned)dc.x >= R_ViewBuffer().width || dc.yl < 0 || dc.yh >= R_ViewBuffer().height) {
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

    const byte* const colormap = dc.colormap;
    R_DrawColumnRows(frac, fracstep, count, [pitch, colormap, &dest, &dest2](byte texel) {
        *dest2 = *dest = colormap[texel];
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
    const int pitch = viewPitch(); // (not reread per pixel)

    // Zero length.
    if (count < 0)
        return;


#ifdef RANGECHECK
    if ((unsigned)dc.x >= R_ViewBuffer().width || dc.yl < 0 || dc.yh >= R_ViewBuffer().height) {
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
    // (The table and the position read once, the position put back after:
    // see R_DrawColumnRows.)
    const byte* const fuzzmap = R_Data().colormaps + 6 * 256;
    int pos = fuzzpos;
    do {
        // Lookup framebuffer, and retrieve
        //  a pixel that is either one column
        //  left or right of the current one.
        // Add index from colormap to index.
        *dest = fuzzmap[dest[fuzzoffset[pos] * pitch]];

        // Clamp table lookup index.
        if (++pos == FUZZTABLE)
            pos = 0;

        dest += pitch;

        frac += fracstep;
    } while (count--);
    fuzzpos = pos;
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
    if ((unsigned)dc.x >= R_ViewBuffer().width || dc.yl < 0 || dc.yh >= R_ViewBuffer().height)
        I_Error("R_DrawShadeColumn: %i to %i at %i", dc.yl, dc.yh, dc.x);
#endif
    const int wide = 1 << detailshift; // (low detail: two pixels a column)
    byte* dest = ylookup[dc.yl] + columnofs[dc.x << detailshift];
    const int pitch = viewPitch();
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
    const int pitch = viewPitch(); // (not reread per pixel)
    if (count < 0)
        return;

#ifdef RANGECHECK
    if ((unsigned)dc.x >= R_ViewBuffer().width || dc.yl < 0 || dc.yh >= R_ViewBuffer().height) {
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
    // (The tables read once: see R_DrawColumnRows.)
    const byte* const colormap = dc.colormap;
    const byte* const translation = dc.translation;
    const byte* const source = dc.source;
    do {
        // Translation tables are used
        //  to map certain colorramps to other ones,
        //  used with PLAY sprites.
        // Thus the "green" ramp of the player 0 sprite
        //  is mapped to gray, red, black/indigo.
        *dest = colormap[translation[source[frac >> FRACBITS]]];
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
#ifdef RANGECHECK
// A span off the frame: its ends and row as they were checked, and the
// frame's and view's sizes (a view sized for another frame, or `span`
// changed meanwhile, tell themselves apart).
[[noreturn]] static void spanOffFrame(const char* drawer, int x1, int x2, int y)
{
    I_Error("%s: %i to %i at %i (frame %ix%i, view %ix%i, detail %i, %s)", drawer, x1, x2, y,
            R_ViewBuffer().width, R_ViewBuffer().height, R_View().viewwidth, R_View().viewheight,
            detailshift, R_HardwareDraws() ? "hardware" : "software");
}

// Whether the span is on the frame (read once: what is checked is told).
static void checkSpan(const char* drawer)
{
    const int x1 = span.x1, x2 = span.x2, y = span.y;
    if (x2 < x1 || x1 < 0 || x2 >= R_ViewBuffer().width ||
        static_cast<unsigned>(y) > R_ViewBuffer().height)
        spanOffFrame(drawer, x1, x2, y);
}
#endif

// Draws the actual span.
void R_DrawSpan()
{
    fixed_t xfrac;
    fixed_t yfrac;
    byte* dest;
    int count;
    int spot;

#ifdef RANGECHECK
    checkSpan("R_DrawSpan");
#endif


    xfrac = span.xfrac;
    yfrac = span.yfrac;

    dest = ylookup[span.y] + columnofs[span.x1];

    // We do not check for zero spans here?
    count = span.x2 - span.x1;

    // (Read once: a byte written to the frame may be anything to the
    // compiler, span's fields too, and they were read again each pixel.)
    const byte* const colormap = span.colormap;
    const byte* const source = span.source;
    const fixed_t xstep = span.xstep;
    const fixed_t ystep = span.ystep;
    auto pixel = [&]() {
        // Current texture index in u,v.
        spot = ((yfrac >> (16 - 6)) & (63 * 64)) + ((xfrac >> 16) & 63);
        // Next step in u,v.
        xfrac += xstep;
        yfrac += ystep;
        // Lookup pixel from flat texture tile,
        //  re-index using light/colormap.
        return colormap[source[spot]];
    };
    int left = count + 1;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Four pixels a store once dest is on a word: the same bytes, a quarter
    // of the stores (the first byte the lowest address's).
    for (; left > 0 && (reinterpret_cast<std::uintptr_t>(dest) & 3) != 0; --left)
        *dest++ = pixel();
    for (; left >= 4; left -= 4) {
        const std::uint32_t c0 = pixel();
        const std::uint32_t c1 = pixel();
        const std::uint32_t c2 = pixel();
        const std::uint32_t c3 = pixel();
        *reinterpret_cast<std::uint32_t*>(dest) = c0 | (c1 << 8) | (c2 << 16) | (c3 << 24);
        dest += 4;
    }
#endif
    for (; left > 0; --left)
        *dest++ = pixel();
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
    checkSpan("R_DrawSpanLow");
#endif

    xfrac = span.xfrac;
    yfrac = span.yfrac;

    // Blocky mode, need to multiply by 2. (The count is not: each step
    // draws two pixels. The original doubled it too, and a floor ran on to
    // twice its width, over what was beside it.)
    dest = ylookup[span.y] + columnofs[span.x1 << 1];

    count = span.x2 - span.x1;
    const byte* const colormap = span.colormap; // (read once: see R_DrawSpan)
    const byte* const source = span.source;
    const fixed_t xstep = span.xstep;
    const fixed_t ystep = span.ystep;
    do {
        spot = ((yfrac >> (16 - 6)) & (63 * 64)) + ((xfrac >> 16) & 63);
        // Lowres/blocky mode does it twice,
        //  while scale is adjusted appropriately.
        const byte c = colormap[source[spot]];
        *dest++ = c;
        *dest++ = c;

        xfrac += xstep;
        yfrac += ystep;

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
    // (The window: R_ExecuteSetViewSize's, in the view buffer.)
    for (int i = 0; i < width; i++)
        columnofs[i] = R_View().viewwindowx + i;
    for (int i = 0; i < height; i++)
        ylookup[i] = g_viewBuffer.pixels + (i + R_View().viewwindowy) * g_viewBuffer.pitch;
}

void R_SetViewBuffer()
{
    if (VIEWSCALE <= 1) {
        g_viewBuffer = {screens[0], SCREENWIDTH, SCREENHEIGHT, SCREENPITCH};
        std::vector<byte>().swap(g_viewLayer); // (its memory too)
        return;
    }
    const int width = SCREENWIDTH * VIEWSCALE, height = SCREENHEIGHT * VIEWSCALE;
    g_viewLayer.resize(static_cast<std::size_t>(width) * height);
    g_viewBuffer = {g_viewLayer.data(), width, height, width};
}

const ViewBuffer& R_ViewBuffer()
{
    // (The frame: as it is now.)
    if (VIEWSCALE <= 1)
        g_viewBuffer = {screens[0], SCREENWIDTH, SCREENHEIGHT, SCREENPITCH};
    return g_viewBuffer;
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
        dest += SCREENPITCH - SCREENWIDTH; // (the row's rest, not shown)
    }
}

void R_FillBackScreen()
{
    int x;
    int y;
    patch_t* patch;

    if (R_View().framewidth == SCREENWIDTH)
        return;

    R_TileBorderFlat(screens[1], SCREENHEIGHT - SBARHEIGHT);

    // The view window is in the frame's columns, patches in the classic
    // screen's (centred in a wider frame, and a taller).
    auto draw = [](int px, int py, patch_t* p) {
        V_DrawPatch(px - WIDESCREENDELTA, py - TALLSCREENDELTA, 1, p);
    };
    const int left = R_View().framex;
    const int right = left + R_View().framewidth;
    const int top = R_View().framey;
    const int bottom = top + R_View().frameheight;

    patch = W_CacheLumpNameAs<patch_t>("brdr_t", PU_CACHE);
    for (x = 0; x < R_View().framewidth; x += 8)
        draw(left + x, top - 8, patch);
    patch = W_CacheLumpNameAs<patch_t>("brdr_b", PU_CACHE);
    for (x = 0; x < R_View().framewidth; x += 8)
        draw(left + x, bottom, patch);
    patch = W_CacheLumpNameAs<patch_t>("brdr_l", PU_CACHE);
    for (y = 0; y < R_View().frameheight; y += 8)
        draw(left - 8, top + y, patch);
    patch = W_CacheLumpNameAs<patch_t>("brdr_r", PU_CACHE);
    for (y = 0; y < R_View().frameheight; y += 8)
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

    if (R_View().framewidth == SCREENWIDTH)
        return;

    top = ((SCREENHEIGHT - SBARHEIGHT) - R_View().frameheight) / 2;
    side = (SCREENWIDTH - R_View().framewidth) / 2;

    // The rows above and below the view whole, its sides between: a row at a
    // time (rows are SCREENPITCH apart, past what is shown: no wrapping
    // round from one row's right side to the next's left).
    for (i = 0; i < SCREENHEIGHT - SBARHEIGHT; i++) {
        ofs = i * SCREENPITCH;
        if (i < top || i >= top + R_View().frameheight) {
            R_VideoErase(ofs, SCREENWIDTH);
        } else {
            R_VideoErase(ofs, side);
            R_VideoErase(ofs + SCREENWIDTH - side, side);
        }
    }

    // ?
    V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT - SBARHEIGHT);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_bloodTables, translationtables, dc, span, fuzzpos, ylookup, columnofs, g_viewBuffer,
         g_viewLayer);

} // namespace engine
