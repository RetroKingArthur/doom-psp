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
//	Here is a core component: drawing the floors and ceilings,
//	 while maintaining a per column clipping list only.
//	Moreover, the sky areas have to be determined.
//
//-----------------------------------------------------------------------------


#include <cstdlib>

#include "core/z_alloc.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "wad/w_wad.h"

#include "core/doomdef.h"
#include "core/doomstat.h"

#include "render/r_local.h"
#include "render/r_sky.h"
#include "render/r_internal.h"

#include "render/r_boom.h"

#include <cstddef>
#include <vector>

namespace engine {


// File-private functions used before their definition.
static void R_MakeSpans(int x, int t1, int b1, int t2, int b2);
static void R_MapPlane(int y, int x1, int x2);


//
// opening
//

// Here comes the obnoxious "visplane". The original games stop at 128;
// a frame that needs more draws the extra ones' spans nowhere (g_spare)
// and the next frame has twice as many.
static std::vector<visplane_t> g_visplanes(128);
static visplane_t* visplanes = g_visplanes.data();
static visplane_t* lastvisplane;
static visplane_t g_sparePlane;
static bool g_visplanesFull = false;
// The planes' rows (visplane_t::top, bottom): the frame's width and two
// more of each, a plane's after another's, in chunks of kChunkPlanes made
// as a frame first reaches them (the spare's by its index, the planes'
// count). Zone blocks a few dozen KB each (NATIVE's: 62 KB): a view with
// many planes on a 32 MB PSP needed 1 MB in one piece, the zone's free
// memory in pieces of 700 KB (Legacy of Rust's MAP13: back to the launcher).
// (Made only as wide as the frame: NATIVE's rows take more than WIDE's.)
constexpr std::size_t kChunkPlanes = 32;
static std::vector<unsigned short*> g_rowChunks;
static int g_rowsWide = 0; // to a plane's top (and its bottom)

static void freePlaneRows()
{
    for (unsigned short* chunk : g_rowChunks)
        if (chunk && Z_Contains(chunk))
            Z_Free(chunk);
    std::vector<unsigned short*>().swap(g_rowChunks); // (its memory too: as at the start)
}

// The rows' memory for the frame's width (made again when it changes).
static void fitPlaneRows()
{
    const int wide = SCREENWIDTH + 2;
    if (wide == g_rowsWide)
        return;
    freePlaneRows();
    g_rowsWide = wide;
}

// Plane `index`'s rows (its top's; its bottom's after them).
static unsigned short* planeRows(std::size_t index)
{
    const std::size_t chunk = index / kChunkPlanes;
    if (chunk >= g_rowChunks.size())
        g_rowChunks.resize(chunk + 1, nullptr);
    const std::size_t perPlane = 2 * static_cast<std::size_t>(g_rowsWide);
    if (!g_rowChunks[chunk]) {
        const std::size_t bytes = kChunkPlanes * perPlane * sizeof(unsigned short);
        g_rowChunks[chunk] =
            static_cast<unsigned short*>(Z_Malloc(static_cast<int>(bytes), PU_STATIC, nullptr));
        // Rows 0, as a vector's were: R_MakeSpans takes a column's bottom
        // for a row unless its top is kNoRow, and reads columns no wall set
        // (a zone block's old bytes: 0xffff, out of every array).
        memset(g_rowChunks[chunk], 0, bytes);
    }
    return g_rowChunks[chunk] + (index % kChunkPlanes) * perPlane;
}

// A plane's rows set to none of its columns.
static void clearPlaneRows(visplane_t* pl)
{
    memset(pl->top, 0xff, static_cast<std::size_t>(g_rowsWide) * sizeof(*pl->top));
}

// A new visplane, or the spare when they are all in use this frame.
static visplane_t* newVisplane()
{
    visplane_t* pl;
    if (lastvisplane == visplanes + g_visplanes.size()) {
        g_visplanesFull = true;
        pl = &g_sparePlane;
    } else
        pl = lastvisplane++;
    const std::size_t index =
        pl == &g_sparePlane ? g_visplanes.size() : static_cast<std::size_t>(pl - visplanes);
    pl->top = planeRows(index);
    pl->bottom = pl->top + g_rowsWide;
    return pl;
}
visplane_t* floorplane;
visplane_t* ceilingplane;

// Wall clipping ranges (each wall's maskedtexturecol, sprtopclip and
// sprbottomclip), in zone chunks: one wall's in one (R_ReserveOpenings), a
// frame's walls in as many as they need, nothing moved; each frame from the
// first again. (One array, doubled as a wide view needed more, took a MB
// in one piece: Legacy of Rust's MAP13 on 32 MB, back to the launcher.)
constexpr std::size_t kOpeningChunk = MAXSCREENWIDTH * 64;
struct OpeningChunk
{
    short* data = nullptr;
    std::size_t size = 0;
};
static std::vector<OpeningChunk> g_openingChunks;
static std::size_t g_openingChunk = 0; // (the one in use)
static short* g_openingEnd = nullptr;
short* lastopening;

// Chunk `index` in use from its start, with room for `count`.
static void useOpeningChunk(std::size_t index, std::size_t count)
{
    if (index == g_openingChunks.size()) {
        g_openingChunks.emplace_back();
        if (index > 0) // (the log: what a view needs, as it grows)
            I_Printf("R_ReserveOpenings: the walls' clips in %zu chunks of %zu KiB\n", index + 1,
                     kOpeningChunk * sizeof(short) / 1024);
    }
    OpeningChunk& chunk = g_openingChunks[index];
    if (chunk.size < count || !chunk.data) {
        if (chunk.data)
            Z_Free(chunk.data);
        chunk.size = std::max(kOpeningChunk, count);
        chunk.data = static_cast<short*>(
            Z_Malloc(static_cast<int>(chunk.size * sizeof(short)), PU_STATIC, nullptr));
    }
    g_openingChunk = index;
    lastopening = chunk.data;
    g_openingEnd = chunk.data + chunk.size;
}

void R_ReserveOpenings(std::size_t count)
{
    if (lastopening && lastopening + count <= g_openingEnd)
        return;
    useOpeningChunk(lastopening ? g_openingChunk + 1 : 0, count);
}

static void freeOpenings()
{
    for (OpeningChunk& chunk : g_openingChunks)
        if (chunk.data && Z_Contains(chunk.data))
            Z_Free(chunk.data);
    std::vector<OpeningChunk>().swap(g_openingChunks); // (its memory too: as at the start)
    g_openingChunk = 0;
    lastopening = g_openingEnd = nullptr;
}


//
// Clip values are the solid pixel bounding the range.
//  floorclip starts out SCREENHEIGHT
//  ceilingclip starts out -1
//
short floorclip[MAXSCREENWIDTH];
short ceilingclip[MAXSCREENWIDTH];

//
// spanstart holds the start of a plane span
// initialized to 0 at start
//
static int spanstart[MAXSCREENHEIGHT];

//
// texture mapping
//
static lighttable_t** planezlight;
static fixed_t planeheight;
static fixed_t planexoffs; // the plane's scroll (Boom)
static fixed_t planeyoffs;

fixed_t yslope[MAXSCREENHEIGHT];
fixed_t distscale[MAXSCREENWIDTH];
static fixed_t basexscale;
static fixed_t baseyscale;

static fixed_t cachedheight[MAXSCREENHEIGHT];
static fixed_t cacheddistance[MAXSCREENHEIGHT];
static fixed_t cachedxstep[MAXSCREENHEIGHT];
static fixed_t cachedystep[MAXSCREENHEIGHT];


//
// R_InitPlanes
// Only at game startup.
//
void R_InitPlanes()
{
    // Doh!
}


// The colormap of the plane being drawn (see visplane_t::colormap).
static const lighttable_t* planeColormap = nullptr;

//
// R_MapPlane
//
// Uses global vars:
//  planeheight
//  span.source
//  basexscale
//  baseyscale
//  view.x
//  view.y
//
// BASIC PRIMITIVE
//
// The plane being drawn's rotation (ID24), and with it the view's turned
// position and step scales.
static angle_t planeRotation = 0;
static fixed_t planeViewX = 0;
static fixed_t planeViewY = 0;
static fixed_t planeXScale = 0;
static fixed_t planeYScale = 0;

static void R_MapPlane(int y, int x1, int x2)
{
    angle_t angle;
    fixed_t distance;
    fixed_t length;
    unsigned index;

#ifdef RANGECHECK
    if (x2 < x1 || x1 < 0 || x2 >= R_View().viewwidth || (unsigned)y > R_View().viewheight) {
        I_Error("R_MapPlane: %i, %i at %i", x1, x2, y);
    }
#endif

    if (planeheight != cachedheight[y]) {
        cachedheight[y] = planeheight;
        distance = cacheddistance[y] = FixedMul(planeheight, yslope[y]);
        span.xstep = cachedxstep[y] = FixedMul(distance, basexscale);
        span.ystep = cachedystep[y] = FixedMul(distance, baseyscale);
    } else {
        distance = cacheddistance[y];
        span.xstep = cachedxstep[y];
        span.ystep = cachedystep[y];
    }

    length = FixedMul(distance, distscale[x1]);
    angle = (R_View().view.angle + xtoviewangle[x1]) >> ANGLETOFINESHIFT;
    span.xfrac = R_View().view.x + FixedMul(finecosine[angle], length) + planexoffs;
    span.yfrac = -R_View().view.y - FixedMul(finesine[angle], length) + planeyoffs;
    if (planeRotation) {
        // (The rows' cached steps are the unturned ones.)
        span.xstep = FixedMul(distance, planeXScale);
        span.ystep = FixedMul(distance, planeYScale);
        angle = (R_View().view.angle + planeRotation + xtoviewangle[x1]) >> ANGLETOFINESHIFT;
        span.xfrac = planeViewX + FixedMul(finecosine[angle], length) + planexoffs;
        span.yfrac = -planeViewY - FixedMul(finesine[angle], length) + planeyoffs;
    }

    if (R_View().view.fixedcolormap)
        span.colormap = R_View().view.fixedcolormap;
    else {
        index = distance >> LIGHTZSHIFT;

        if (index >= MAXLIGHTZ)
            index = MAXLIGHTZ - 1;

        lighttable_t* lit = planezlight[index];
        if (viewdistance.fadeFar) [[unlikely]]
            lit = R_FadeLight(lit, distance);
        span.colormap = R_Rebase(lit, planeColormap, R_Data().colormaps);
    }

    span.y = y;
    span.x1 = x1;
    span.x2 = x2;

    // high or low detail
    platform::setPhase(platform::Phase::Floors); // (HW TEST SAMPLE's: drawing it)
    spanfunc();
    platform::setPhase(platform::Phase::FloorSetup);
}


//
// R_ClearPlanes
// At begining of frame.
//
void R_ClearPlanes()
{
    int i;
    angle_t angle;

    // opening / clipping determination
    for (i = 0; i < R_View().viewwidth; i++) {
        floorclip[i] = R_View().viewheight;
        ceilingclip[i] = -1;
    }

    if (g_visplanesFull) {
        g_visplanes.resize(g_visplanes.size() * 2);
        visplanes = g_visplanes.data();
        I_Printf("R_ClearPlanes: room for %zu planes, their rows in chunks of %zu KiB\n",
                 g_visplanes.size(),
                 kChunkPlanes * 2 * static_cast<std::size_t>(g_rowsWide) * sizeof(short) / 1024);
        g_visplanesFull = false;
    }
    fitPlaneRows();
    lastvisplane = visplanes;
    useOpeningChunk(0, 0); // (the frame's openings from the first chunk)

    // texture calculation
    memset(cachedheight, 0, sizeof(cachedheight));

    // left to right mapping
    angle = (R_View().view.angle - ANG90) >> ANGLETOFINESHIFT;

    // scale will be unit scale at SCREENWIDTH/2 distance
    basexscale = FixedDiv(finecosine[angle], R_View().projection);
    baseyscale = -FixedDiv(finesine[angle], R_View().projection);
}


//
// R_FindPlane
//
visplane_t* R_FindPlane(fixed_t height, int picnum, int lightlevel, fixed_t xoffs, fixed_t yoffs,
                        const lighttable_t* colormap, angle_t rotation)
{
    visplane_t* check;

    if (!colormap)
        colormap = R_FrameColormap();
    if (picnum == R_Data().skyflatnum || (picnum & PL_SKYFLAT)) {
        height = 0; // all skys map together
        lightlevel = 0;
        colormap = R_FrameColormap();
        rotation = 0;
    }

    for (check = visplanes; check < lastvisplane; check++) {
        if (height == check->height && picnum == check->picnum && lightlevel == check->lightlevel &&
            xoffs == check->xoffs && yoffs == check->yoffs && colormap == check->colormap &&
            rotation == check->rotation) {
            break;
        }
    }


    if (check < lastvisplane)
        return check;

    check = newVisplane();

    check->height = height;
    check->picnum = picnum;
    check->lightlevel = lightlevel;
    check->xoffs = xoffs;
    check->yoffs = yoffs;
    check->colormap = colormap;
    check->rotation = rotation;
    check->minx = SCREENWIDTH;
    check->maxx = -1;

    clearPlaneRows(check);

    return check;
}


//
// R_CheckPlane
//
visplane_t* R_CheckPlane(visplane_t* pl, int start, int stop)
{
    int intrl;
    int intrh;
    int unionl;
    int unionh;
    int x;

    if (start < pl->minx) {
        intrl = pl->minx;
        unionl = start;
    } else {
        unionl = pl->minx;
        intrl = start;
    }

    if (stop > pl->maxx) {
        intrh = pl->maxx;
        unionh = stop;
    } else {
        unionh = pl->maxx;
        intrh = stop;
    }

    for (x = intrl; x <= intrh; x++)
        if (pl->top[x + 1] != visplane_t::kNoRow)
            break;

    if (x > intrh) {
        pl->minx = unionl;
        pl->maxx = unionh;

        // use the same one
        return pl;
    }

    // make a new visplane
    visplane_t* const from = pl;
    pl = newVisplane();
    pl->height = from->height;
    pl->picnum = from->picnum;
    pl->lightlevel = from->lightlevel;
    pl->xoffs = from->xoffs;
    pl->yoffs = from->yoffs;
    pl->colormap = from->colormap;
    pl->rotation = from->rotation;
    pl->minx = start;
    pl->maxx = stop;

    clearPlaneRows(pl);

    return pl;
}


//
// R_MakeSpans
//
static void R_MakeSpans(int x, int t1, int b1, int t2, int b2)
{
    while (t1 < t2 && t1 <= b1) {
        R_MapPlane(t1, spanstart[t1], x - 1);
        t1++;
    }
    while (b1 > b2 && b1 >= t1) {
        R_MapPlane(b1, spanstart[b1], x - 1);
        b1--;
    }

    while (t2 < t1 && t2 <= b2) {
        spanstart[t2] = x;
        t2++;
    }
    while (b2 > b1 && b2 >= t2) {
        spanstart[b2] = x;
        b2--;
    }
}


//
// One layer of a sky over a plane's columns: scrolled, scaled, and a
// masked one (an ID24 foreground) through a table showing what is behind
// its palette index 0.
//
static void R_DrawSkyLayer(const visplane_t* pl, const SkyLayer& layer, angle_t angleOffset,
                           angle_t flip)
{
    static std::vector<byte> skyTranslucency;
    PER_GAME(skyTranslucency);
    if (layer.masked && skyTranslucency.empty()) {
        skyTranslucency.resize(256 * 256);
        for (int behind = 0; behind < 256; ++behind)
            for (int texel = 0; texel < 256; ++texel)
                skyTranslucency[(static_cast<std::size_t>(behind) * 256) + texel] =
                    static_cast<byte>(texel == 0 ? behind : texel);
    }
    dc.iscale = FixedMul(pspriteyiscale >> detailshift, layer.yscale);
    dc.texturemid = layer.mid + layer.yoffset;
    dc.texheight = R_Data().textureheight[layer.texture] >> FRACBITS;
    if (layer.masked) {
        dc.tranmap = skyTranslucency.data();
        colfunc = basecolfunc == R_DrawColumnLow ? R_DrawTLColumnLow : R_DrawTLColumn;
    }
    // (Its scrolling: sky columns, in angles.)
    const angle_t skyangle = R_View().view.angle + angleOffset +
                             (static_cast<angle_t>(layer.xoffset) << (ANGLETOSKYSHIFT - FRACBITS));
    for (int x = pl->minx; x <= pl->maxx; x++) {
        dc.yl = pl->top[x + 1];
        dc.yh = pl->bottom[x + 1];
        if (dc.yl <= dc.yh) {
            int column = static_cast<int>(((skyangle + xtoviewangle[x]) ^ flip) >> ANGLETOSKYSHIFT);
            if (layer.xscale != FRACUNIT)
                column = static_cast<int>((static_cast<std::int64_t>(column) * layer.xscale) >>
                                          FRACBITS);
            dc.x = x;
            dc.source = R_GetColumn(layer.texture, column);
            colfunc();
        }
    }
    colfunc = basecolfunc;
}

//
// R_DrawPlanes
// At the end of each frame.
//
void R_DrawPlanes()
{
    visplane_t* pl;
    int light;
    int x;
    int stop;

#ifdef RANGECHECK
    if (ds_p - drawsegs > R_DrawSegCapacity())
        I_Error("R_DrawPlanes: drawsegs overflow (%i)", static_cast<int>(ds_p - drawsegs));

#endif

    for (pl = visplanes; pl < lastvisplane; pl++) {
        if (pl->minx > pl->maxx)
            continue;


        // sky flat
        if (pl->picnum == R_Data().skyflatnum || (pl->picnum & PL_SKYFLAT)) {
            // Sky is allways drawn full bright,
            //  i.e. colormaps[0] is used.
            // Because of this hack, sky is not affected
            //  by INVUL inverse mapping.
            dc.colormap = const_cast<lighttable_t*>(R_FrameColormap()); // (Boom: the view's)
            if ((pl->picnum & PL_SKYFLAT) && !(pl->picnum & PL_SKYTEXTURE)) {
                // A line's (Boom's sky transfer).
                const SkyTransfer sky = R_SkyTransfer(pl->picnum & ~PL_SKYFLAT);
                const SkyLayer layer{
                    sky.texture, sky.rowOffset - 28 * FRACUNIT, 0, 0, FRACUNIT, FRACUNIT, false};
                R_DrawSkyLayer(pl, layer, static_cast<angle_t>(sky.columnOffset),
                               sky.flip ? ~0u : 0u);
                continue;
            }
            // The level's, or a flat's (ID24): its SKYDEFS layers.
            const int skytex =
                (pl->picnum & PL_SKYTEXTURE) ? (pl->picnum & 0xffff) : R_Data().skytexture;
            SkyLayer layers[2];
            const int count = R_SkyLayers(skytex, layers);
            for (int i = 0; i < count; ++i)
                R_DrawSkyLayer(pl, layers[i], 0, 0);
            continue;
        }

        // regular flat
        span.source =
            W_CacheLumpNumAs<byte>(firstflat + R_Data().flattranslation[pl->picnum], PU_STATIC);

        planeheight = abs(pl->height - R_View().view.z);
        planexoffs = pl->xoffs;
        planeyoffs = pl->yoffs;
        // ID24's rotation: the view's position and angle turned with the
        // flat (Odamex's and Woof's sums).
        planeRotation = pl->rotation;
        if (planeRotation) {
            const fixed_t s = finesine[planeRotation >> ANGLETOFINESHIFT];
            const fixed_t c = finecosine[planeRotation >> ANGLETOFINESHIFT];
            const fixed_t vx = R_View().view.x;
            const fixed_t vy = R_View().view.y;
            planeViewX = FixedMul(vx, c) - FixedMul(vy, s);
            planeViewY = FixedMul(vx, s) + FixedMul(vy, c);
            const unsigned a = (R_View().view.angle + planeRotation - ANG90) >> ANGLETOFINESHIFT;
            planeXScale = FixedDiv(finecosine[a], R_View().projection);
            planeYScale = -FixedDiv(finesine[a], R_View().projection);
        }
        light = (pl->lightlevel >> LIGHTSEGSHIFT) + R_View().view.extralight;

        if (light >= LIGHTLEVELS)
            light = LIGHTLEVELS - 1;

        if (light < 0)
            light = 0;

        planezlight = zlight[light];
        planeColormap = pl->colormap;

        pl->top[pl->maxx + 2] = visplane_t::kNoRow; // column maxx+1
        pl->top[pl->minx] = visplane_t::kNoRow;     // column minx-1

        stop = pl->maxx + 1;

        for (x = pl->minx; x <= stop; x++) {
            R_MakeSpans(x, pl->top[x], // column x-1
                        pl->bottom[x],
                        pl->top[x + 1], // column x
                        pl->bottom[x + 1]);
        }

        Z_ChangeTag(span.source, PU_CACHE);
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(floorplane, ceilingclip, lastopening, ceilingplane, yslope, distscale, floorclip,
         basexscale, baseyscale, planeViewX, planeViewY, planexoffs, planeyoffs, cachedxstep,
         cachedystep, planeheight, planeXScale, planeYScale, planezlight, cachedheight,
         g_sparePlane, lastvisplane, planeColormap, planeRotation, cacheddistance, g_visplanesFull,
         spanstart);
PER_GAME_REMADE([] {
    std::vector<visplane_t>(128).swap(g_visplanes);
    visplanes = g_visplanes.data();
    freePlaneRows();
    g_rowsWide = 0;
    freeOpenings();
});

} // namespace engine
