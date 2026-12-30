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
//	Rendering main loop and setup functions,
//	 utility functions (BSP, geometry, trigonometry).
//	See tables.c, too.
//
//-----------------------------------------------------------------------------


#include "platform/Platform.h"
#include "sys/i_system.h"
#include "core/per_game.h"
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <algorithm>


#include "core/doomdef.h"
#include "game/d_net.h"

#include "core/m_bbox.h"

#include "render/r_hw.h"
#include "wad/w_wad.h"
#include "core/z_zone.h"
#include "render/v_video.h"
#include "render/v_buttons.h"
#include "render/r_quality.h"
#include "render/r_local.h"
#include "render/r_renderer.h"
#include "render/r_interp.h"
#include "ui/m_menu.h"
#include "render/r_sky.h"
#include "render/r_internal.h"
#include "game/m_settings.h"
#include "play/p_local.h"

namespace engine {


// File-private functions used before their definition.


// Fineangles in the SCREENWIDTH wide window.
constexpr auto FIELDOFVIEW = 2048;


// increment every time a check is made
namespace validcount_internal {
int g_validcount = 1;
} // namespace validcount_internal

void R_NewValidCount()
{
    ++validcount_internal::g_validcount;
}


static int centerx;
int centery;

fixed_t centerxfrac;
fixed_t centeryfrac;

// just for profiling purposes
static int framecount;

int sscount;

namespace view_internal {
RenderView g_view;
} // namespace view_internal

// 0 = high, 1 = low
int detailshift;

//
// precalculated math tables
//
angle_t clipangle;

// The viewangletox[view.angle + FINEANGLES/4] lookup
// maps the visible view angles to screen X coordinates,
// flattening the arc to a flat projection plane.
// There will be many angles mapped to the same X.
int viewangletox[FINEANGLES / 2];

// The xtoviewangleangle[] table maps a screen pixel
// to the lowest view.angle that maps back to x ranges
// from clipangle to -clipangle.
angle_t xtoviewangle[MAXVIEWWIDTH + 1];


// UNUSED.
// The finetangentgent[angle+FINEANGLES/4] table
// holds the fixed_t tangent values for view angles,
// ranging from MININT to 0 to MAXINT.
// fixed_t		finetangent[FINEANGLES/2];

// fixed_t		finesine[5*FINEANGLES/4];
const fixed_t* const finecosine = &finesine[FINEANGLES / 4];


lighttable_t* scalelight[LIGHTLEVELS][MAXLIGHTSCALE];
static lighttable_t* scalelightfixed[MAXLIGHTSCALE];
lighttable_t* zlight[LIGHTLEVELS][MAXLIGHTZ];


void (*colfunc)();
void (*basecolfunc)();
void (*fuzzcolfunc)();
void (*transcolfunc)();
void (*spanfunc)();

//
// R_PointOnSide
// Traverse BSP (sub) tree,
//  check point against partition plane.
// Returns side 0 (front) or 1 (back).
//
// (For a node and its packed copy alike: the same partition.)
template <typename Node>
static int pointOnSide(fixed_t x, fixed_t y, const Node* node)
{
    fixed_t dx;
    fixed_t dy;
    fixed_t left;
    fixed_t right;

    if (!node->dx) {
        if (x <= node->x)
            return node->dy > 0;

        return node->dy < 0;
    }
    if (!node->dy) {
        if (y <= node->y)
            return node->dx < 0;

        return node->dx > 0;
    }

    dx = (x - node->x);
    dy = (y - node->y);

    // Try to quickly decide by looking at sign bits.
    if ((node->dy ^ node->dx ^ dx ^ dy) & 0x80000000) {
        if ((node->dy ^ dx) & 0x80000000) {
            // (left is negative)
            return 1;
        }
        return 0;
    }

    left = FixedMul(node->dy >> FRACBITS, dx);
    right = FixedMul(dy, node->dx >> FRACBITS);

    if (right < left) {
        // front side
        return 0;
    }
    // back side
    return 1;
}


int R_PointOnSide(fixed_t x, fixed_t y, node_t* node)
{
    return pointOnSide(x, y, node);
}


int R_PointOnSegSide(fixed_t x, fixed_t y, seg_t* line)
{
    fixed_t lx;
    fixed_t ly;
    fixed_t ldx;
    fixed_t ldy;
    fixed_t dx;
    fixed_t dy;
    fixed_t left;
    fixed_t right;

    lx = line->v1->x;
    ly = line->v1->y;

    ldx = line->v2->x - lx;
    ldy = line->v2->y - ly;

    if (!ldx) {
        if (x <= lx)
            return ldy > 0;

        return ldy < 0;
    }
    if (!ldy) {
        if (y <= ly)
            return ldx < 0;

        return ldx > 0;
    }

    dx = (x - lx);
    dy = (y - ly);

    // Try to quickly decide by looking at sign bits.
    if ((ldy ^ ldx ^ dx ^ dy) & 0x80000000) {
        if ((ldy ^ dx) & 0x80000000) {
            // (left is negative)
            return 1;
        }
        return 0;
    }

    left = FixedMul(ldy >> FRACBITS, dx);
    right = FixedMul(dy, ldx >> FRACBITS);

    if (right < left) {
        // front side
        return 0;
    }
    // back side
    return 1;
}


//
// R_PointToAngle
// To get a global angle from cartesian coordinates,
//  the coordinates are flipped until they are in
//  the first octant of the coordinate system, then
//  the y (<=x) is scaled and divided by x to get a
//  tangent (slope) value which is looked up in the
//  tantoangle[] table.

//


angle_t R_PointToAngle(fixed_t x, fixed_t y)
{
    return R_AngleOf(x - R_View().view.x, y - R_View().view.y);
}

angle_t R_AngleFromTo(fixed_t x1, fixed_t y1, fixed_t x2, fixed_t y2)
{
    return R_AngleOf(x2 - x1, y2 - y1);
}

angle_t R_AngleOf(fixed_t x, fixed_t y)
{
    if ((!x) && (!y))
        return 0;

    if (x >= 0) {
        // x >=0
        if (y >= 0) {
            // y>= 0

            if (x > y) {
                // octant 0
                return tantoangle[SlopeDiv(y, x)];
            } else {
                // octant 1
                return ANG90 - 1 - tantoangle[SlopeDiv(x, y)];
            }
        } else {
            // y<0
            y = -y;

            if (x > y) {
                // octant 8
                return -tantoangle[SlopeDiv(y, x)];
            } else {
                // octant 7
                return ANG270 + tantoangle[SlopeDiv(x, y)];
            }
        }
    } else {
        // x<0
        x = -x;

        if (y >= 0) {
            // y>= 0
            if (x > y) {
                // octant 3
                return ANG180 - 1 - tantoangle[SlopeDiv(y, x)];
            } else {
                // octant 2
                return ANG90 + tantoangle[SlopeDiv(x, y)];
            }
        } else {
            // y<0
            y = -y;

            if (x > y) {
                // octant 4
                return ANG180 + tantoangle[SlopeDiv(y, x)];
            } else {
                // octant 5
                return ANG270 - 1 - tantoangle[SlopeDiv(x, y)];
            }
        }
    }
    return 0;
}


angle_t R_PointToAngle2(fixed_t x1, fixed_t y1, fixed_t x2, fixed_t y2)
{
    R_EditView().view.x = x1;
    R_EditView().view.y = y1;

    return R_PointToAngle(x2, y2);
}


fixed_t R_PointToDist(fixed_t x, fixed_t y)
{
    int angle;
    fixed_t dx;
    fixed_t dy;
    fixed_t temp;
    fixed_t dist;

    dx = abs(x - R_View().view.x);
    dy = abs(y - R_View().view.y);

    if (dy > dx) {
        temp = dx;
        dx = dy;
        dy = temp;
    }

    // Point at the viewpoint: vanilla computed FixedDiv(0,0) = MAXINT and
    // indexed tantoangle far out of bounds (a fault on the PSP). The final
    // FixedDiv(0, finesine[...]) is always 0, so return that directly.
    if (dx == 0)
        return 0;

    angle = (tantoangle[FixedDiv(dy, dx) >> DBITS] + ANG90) >> ANGLETOFINESHIFT;

    // use as cosine
    dist = FixedDiv(dx, finesine[angle]);

    return dist;
}


//
// R_InitPointToAngle
//
static void R_InitPointToAngle()
{
    // UNUSED - now getting from tables.c
}


//
// R_ScaleFromGlobalAngle
// Returns the texture mapping scale
//  for the current line (horizontal span)
//  at the given angle.
// rw_distance must be calculated first.
//
fixed_t R_ScaleFromGlobalAngle(angle_t visangle)
{
    fixed_t scale;
    // Unsigned, as angles are (linuxdoom used int, so angles past 180
    // degrees went negative and indexed before the start of finesine).
    angle_t anglea;
    angle_t angleb;
    int sinea;
    int sineb;
    fixed_t num;
    int den;

    // UNUSED

    anglea = ANG90 + (visangle - R_View().view.angle);
    angleb = ANG90 + (visangle - rw_normalangle);

    // both sines are allways positive
    sinea = finesine[anglea >> ANGLETOFINESHIFT];
    sineb = finesine[angleb >> ANGLETOFINESHIFT];
    num = SQUAREPIXELS ? FixedMul(R_View().yprojection, sineb)
                       : FixedMul(R_View().projection, sineb) << detailshift;
    den = FixedMul(rw_distance, sinea);

    if (den > num >> 16) {
        scale = FixedDiv(num, den);

        if (scale > 64 * FRACUNIT)
            scale = 64 * FRACUNIT;
        else if (scale < 256)
            scale = 256;
    } else
        scale = 64 * FRACUNIT;

    return scale;
}


//
// R_InitTables
//
static void R_InitTables()
{
    // UNUSED: now getting from tables.c
}


//
// R_InitTextureMapping
//
static void R_InitTextureMapping()
{
    int i;
    int x;
    int t;
    fixed_t focallength;

    // Use tangent table to generate viewangletox:
    //  viewangletox will give the next greatest x
    //  after the view angle.
    //
    // Calc focallength
    //  so FIELDOFVIEW angles covers the classic screen's width (a wider
    //  view sees more at the sides).
    focallength = FixedDiv(R_View().projection, finetangent[FINEANGLES / 4 + FIELDOFVIEW / 2]);

    for (i = 0; i < FINEANGLES / 2; i++) {
        if (finetangent[i] > FRACUNIT * 2)
            t = -1;
        else if (finetangent[i] < -FRACUNIT * 2)
            t = R_View().viewwidth + 1;
        else {
            t = FixedMul(finetangent[i], focallength);
            t = (centerxfrac - t + FRACUNIT - 1) >> FRACBITS;

            if (t < -1)
                t = -1;
            else if (t > R_View().viewwidth + 1)
                t = R_View().viewwidth + 1;
        }
        viewangletox[i] = t;
    }

    // Scan viewangletox[] to generate xtoviewangle[]:
    //  xtoviewangle will give the smallest view angle
    //  that maps to x.
    for (x = 0; x <= R_View().viewwidth; x++) {
        i = 0;
        while (viewangletox[i] > x)
            i++;
        xtoviewangle[x] = (i << ANGLETOFINESHIFT) - ANG90;
    }

    // Take out the fencepost cases from viewangletox.
    for (i = 0; i < FINEANGLES / 2; i++) {
        t = FixedMul(finetangent[i], focallength);
        t = centerx - t;

        if (viewangletox[i] == -1)
            viewangletox[i] = 0;
        else if (viewangletox[i] == R_View().viewwidth + 1)
            viewangletox[i] = R_View().viewwidth;
    }

    clipangle = xtoviewangle[0];
}


//
// R_InitLightTables
// Only inits the zlight table,
//  because the scalelight table changes with view size.
//
constexpr auto DISTMAP = 2;

static void R_InitLightTables()
{
    int i;
    int j;
    int level;
    int startmap;
    int scale;

    // Calculate the light levels to use
    //  for each level / distance combination.
    for (i = 0; i < LIGHTLEVELS; i++) {
        startmap = ((LIGHTLEVELS - 1 - i) * 2) * NUMCOLORMAPS / LIGHTLEVELS;
        for (j = 0; j < MAXLIGHTZ; j++) {
            scale = FixedDiv((ORIGWIDTH / 2 * FRACUNIT), (j + 1) << LIGHTZSHIFT);
            scale >>= LIGHTSCALESHIFT;
            level = startmap - scale / DISTMAP;

            if (level < 0)
                level = 0;

            if (level >= NUMCOLORMAPS)
                level = NUMCOLORMAPS - 1;

            zlight[i][j] = R_Data().colormaps + level * 256;
        }
    }
}


//
// R_SetViewSize
// Do not really change anything here,
//  because it might be in the middle of a refresh.
// The change will take effect next refresh.
//
static int setblocks;
static int setdetail;


void R_ApplyViewSettings()
{
    R_SetViewSize(M_Settings().screenblocks, M_Settings().detailLevel);
}

void R_SetViewSize(int blocks, int detail)
{
    R_EditView().setsizeneeded = true;
    setblocks = blocks;
    setdetail = detail;
}


//
// R_ExecuteSetViewSize
//
void R_ExecuteSetViewSize()
{
    fixed_t cosadj;
    fixed_t dy;
    int i;
    int j;
    int level;
    int startmap;

    R_EditView().setsizeneeded = false;

    if (SQUAREPIXELS) {
        // Square pixels: the classic screen's width is the 4:3 one of the
        // frame's height (WIDE's view, at the display's pixels); the window
        // above the status bar at its own height.
        const int classic = SCREENHEIGHT * 4 / 3;
        const bool full = setblocks == 11;
        R_EditView().scaledviewwidth = full ? SCREENWIDTH : (setblocks * SCREENWIDTH / 10) & ~7;
        R_EditView().nonwidewidth = (full ? classic : setblocks * classic / 10) & ~1;
        R_EditView().viewheight =
            full ? SCREENHEIGHT
                 : (setblocks * (SCREENHEIGHT - 32) / 10) & ~7; // (the status bar 32 rows)
    } else if (setblocks == 11) {
        R_EditView().scaledviewwidth = SCREENWIDTH;
        R_EditView().nonwidewidth = ORIGWIDTH;
        R_EditView().viewheight = SCREENHEIGHT;
    } else {
        // (The classic screen's setblocks * 32, in a wider frame as wide
        // in proportion.)
        R_EditView().scaledviewwidth = (setblocks * SCREENWIDTH / 10) & ~7;
        R_EditView().nonwidewidth = setblocks * 32;
        R_EditView().viewheight = (setblocks * 168 / 10) & ~7;
    }

    // The window in the frame: centred, above the status bar unless the
    // view is the frame's whole width.
    RenderView& window = R_EditView();
    window.framewidth = window.scaledviewwidth;
    window.frameheight = window.viewheight;
    window.framex = (SCREENWIDTH - window.framewidth) >> 1;
    window.framey = window.framewidth == SCREENWIDTH
                        ? 0
                        : (SCREENHEIGHT - SBARHEIGHT - window.frameheight) >> 1;
    // The view's own: VIEWSCALE times that, in its buffer (a view layer's,
    // or the frame's, the same, at 1).
    window.scaledviewwidth *= VIEWSCALE;
    window.nonwidewidth *= VIEWSCALE;
    window.viewheight *= VIEWSCALE;
    window.viewwindowx = window.framex * VIEWSCALE;
    window.viewwindowy = window.framey * VIEWSCALE;
    R_SetViewBuffer();

    // (DETAIL is this renderer's: the weapon over the hardware's scene, drawn
    // here too, stays at its full width.)
    // (AUTO's DETAIL LOW too: render/r_quality.)
    detailshift = R_HardwareDraws() ? 0 : (setdetail || R_Quality().lowDetail ? 1 : 0);
    R_EditView().viewwidth = R_EditView().scaledviewwidth >> detailshift;
    // In the columns drawn, as viewwidth.
    const int nonwide = R_View().nonwidewidth >> detailshift;

    centery = R_View().viewheight / 2;
    centerx = R_View().viewwidth / 2;
    centerxfrac = centerx << FRACBITS;
    centeryfrac = centery << FRACBITS;
    // The scale: as on the classic screen, however wide the view.
    R_EditView().projection = (nonwide / 2) << FRACBITS;
    R_EditView().yprojection = SQUAREPIXELS ? R_View().nonwidewidth * 3 * FRACUNIT / 5
                                            : (R_View().nonwidewidth / 2) << FRACBITS;

    if (!detailshift) {
        colfunc = basecolfunc = R_DrawColumn;
        fuzzcolfunc = R_DrawFuzzColumn;
        transcolfunc = R_DrawTranslatedColumn;
        spanfunc = R_DrawSpan;
    } else {
        colfunc = basecolfunc = R_DrawColumnLow;
        fuzzcolfunc = R_DrawFuzzColumnLow;
        transcolfunc = R_DrawTranslatedColumnLow;
        spanfunc = R_DrawSpanLow;
    }

    R_InitBuffer(R_View().scaledviewwidth, R_View().viewheight);

    R_InitTextureMapping();

    // psprite scales
    pspritescale = FRACUNIT * nonwide / ORIGWIDTH;
    pspriteiscale = FRACUNIT * ORIGWIDTH / nonwide;
    // (Its rows: SQUAREPIXELS's 1.2 times as many.)
    pspriteyscale = SQUAREPIXELS ? pspritescale * 6 / 5 : pspritescale;
    pspriteyiscale = SQUAREPIXELS ? FixedDiv(FRACUNIT, pspriteyscale) : pspriteiscale;

    // thing clipping
    for (i = 0; i < R_View().viewwidth; i++)
        screenheightarray[i] = R_View().viewheight;

    // planes
    for (i = 0; i < R_View().viewheight; i++) {
        dy = ((i - R_View().viewheight / 2) << FRACBITS) + FRACUNIT / 2;
        dy = abs(dy);
        yslope[i] = FixedDiv(R_View().yprojection, dy);
    }

    for (i = 0; i < R_View().viewwidth; i++) {
        cosadj = abs(finecosine[xtoviewangle[i] >> ANGLETOFINESHIFT]);
        distscale[i] = FixedDiv(FRACUNIT, cosadj);
    }

    // Calculate the light levels to use
    //  for each level / scale combination.
    // (A wall's scale is its rows': SQUAREPIXELS's 1.2 times the columns'.)
    const int lightwidth = SQUAREPIXELS ? R_View().nonwidewidth * 6 / 5 : R_View().nonwidewidth;
    for (i = 0; i < LIGHTLEVELS; i++) {
        startmap = ((LIGHTLEVELS - 1 - i) * 2) * NUMCOLORMAPS / LIGHTLEVELS;
        for (j = 0; j < MAXLIGHTSCALE; j++) {
            level = startmap - j * ORIGWIDTH / lightwidth / DISTMAP;

            if (level < 0)
                level = 0;

            if (level >= NUMCOLORMAPS)
                level = NUMCOLORMAPS - 1;

            scalelight[i][j] = R_Data().colormaps + level * 256;
        }
    }
}


//
// R_Init
//


void R_Init()
{
    R_InitData();
    I_Printf("\nR_InitData");
    R_InitPointToAngle();
    I_Printf("\nR_InitPointToAngle");
    R_InitTables();
    // viewwidth / viewheight / detailLevel are set by the defaults
    I_Printf("\nR_InitTables");

    R_ApplyViewSettings();
    R_InitPlanes();
    I_Printf("\nR_InitPlanes");
    R_InitLightTables();
    I_Printf("\nR_InitLightTables");
    R_InitSkyMap();
    R_LoadSkyDefs();
    I_Printf("\nR_InitSkyMap");
    R_InitTranslationTables();
    I_Printf("\nR_InitTranslationsTables");
    R_InitRenderers();

    framecount = 0;
}


//
// R_PointInSubsector
//
subsector_t* R_PointInSubsector(fixed_t x, fixed_t y)
{
    node_t* node;
    int side;
    int nodenum;

    // single subsector is a special case
    if (!P_Level().nodes.size())
        return P_Level().subsectors;

    nodenum = P_Level().nodes.size() - 1;

    // (Each thing's move asks: the packed nodes, 24 bytes where node_t is
    // 40, once the level has them, P_InitSight.)
    if (const PackedNode* packed = P_PackedNodes()) {
        while (!(nodenum & NF_SUBSECTOR)) {
            const PackedNode* at = &packed[nodenum];
            nodenum = at->children[pointOnSide(x, y, at)];
        }
        return &P_Level().subsectors[nodenum & ~NF_SUBSECTOR];
    }
    while (!(nodenum & NF_SUBSECTOR)) {
        node = &P_Level().nodes[nodenum];
        side = R_PointOnSide(x, y, node);
        nodenum = node->children[side];
    }

    return &P_Level().subsectors[nodenum & ~NF_SUBSECTOR];
}


//
// R_SetupFrame
//
void R_SetupFrame(player_t* player)
{
    int i;

    // (Between tics, FRAME RATE 60: part way along the last tic's move.)
    const InterpPlace place = R_InterpView(player);
    R_EditView().view.player = player;
    R_EditView().view.x = place.x;
    R_EditView().view.y = place.y;
    R_EditView().view.angle = place.angle + R_EditView().viewangleoffset;
    R_EditView().view.extralight = player->extralight;

    R_EditView().view.z = place.z;

    R_EditView().view.sin = finesine[R_EditView().view.angle >> ANGLETOFINESHIFT];
    R_EditView().view.cos = finecosine[R_EditView().view.angle >> ANGLETOFINESHIFT];

    sscount = 0;

    // Boom: in a deep-water sector (242), the view below the water, in it or
    // above its ceiling has its control sector's colormap.
    int colormap = 0;
    if (const sector_t* sector = player->mo->subsector->sector; sector->heightsec >= 0) {
        const sector_t& control = P_Level().sectors[sector->heightsec];
        colormap = R_EditView().view.z < control.floorheight     ? control.bottommap
                   : R_EditView().view.z > control.ceilingheight ? control.topmap
                                                                 : control.midmap;
    }
    R_SetFrameColormap(colormap);

    if (player->fixedcolormap) {
        R_EditView().view.fixedcolormap = const_cast<lighttable_t*>(R_FrameColormap()) +
                                          player->fixedcolormap * 256 * sizeof(lighttable_t);

        walllights = scalelightfixed;

        for (i = 0; i < MAXLIGHTSCALE; i++)
            scalelightfixed[i] = R_View().view.fixedcolormap;
    } else
        R_EditView().view.fixedcolormap = nullptr;

    framecount++;
    R_NewValidCount();
}


// NetUpdate during the view's drawing: this player's commands (and the
// bots') are made from the game as it is, not as a frame between tics
// draws it (render/r_interp).
static void R_NetUpdate()
{
    const InterpPause pause;
    NetUpdate();
}

//
// R_RenderView
//
ViewDistance viewdistance;

bool R_BoxBeyondDistance(const fixed_t* box)
{
    const auto units = [](fixed_t v) { return static_cast<float>(v) / FRACUNIT; };
    const float ex = units(R_View().view.x);
    const float ey = units(R_View().view.y);
    const float dx = std::max({units(box[BOXLEFT]) - ex, ex - units(box[BOXRIGHT]), 0.0f});
    const float dy = std::max({units(box[BOXBOTTOM]) - ey, ey - units(box[BOXTOP]), 0.0f});
    return dx * dx + dy * dy > viewdistance.cut2;
}

lighttable_t* R_FadeLight(lighttable_t* lit, fixed_t depth)
{
    if (depth <= viewdistance.fadeNear)
        return lit;
    lighttable_t* const maps = R_Data().colormaps;
    const int level = static_cast<int>((lit - maps) / 256);
    if (level < 0 || level >= NUMCOLORMAPS)
        return lit; // (not one of the light's rows)
    const int t = depth >= viewdistance.fadeFar
                      ? 256
                      : static_cast<int>(std::int64_t{depth - viewdistance.fadeNear} * 256 /
                                         (viewdistance.fadeFar - viewdistance.fadeNear));
    const int faded = level + ((NUMCOLORMAPS - 1 - level) * t + 128) / 256;
    return maps + faded * 256;
}

// This frame's DRAW DISTANCE; with one, the view black first (what lies
// beyond is not drawn).
static void R_SetupDistance()
{
    const float distance = R_FrameQuality().distance;
    viewdistance.fadeFar = static_cast<fixed_t>(distance * FRACUNIT);
    viewdistance.fadeNear = viewdistance.fadeFar / 2;
    viewdistance.cut2 = distance * distance;
    if (distance <= 0)
        return;
    static const byte* palette = nullptr;
    static byte black = 0;
    PER_GAME(palette, black);
    const byte* now = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    if (now != palette) {
        palette = now;
        black = static_cast<byte>(V_NearestColour(now, 0, 0, 0));
    }
    const ViewBuffer& buffer = R_ViewBuffer();
    for (int y = 0; y < R_View().viewheight; ++y)
        std::memset(buffer.pixels + (R_View().viewwindowy + y) * buffer.pitch +
                        R_View().viewwindowx,
                    black, static_cast<std::size_t>(R_View().scaledviewwidth));
}

void R_RenderPlayerView(player_t* player)
{
    R_SetupFrame(player);
    R_SetupDistance();

    // Clear buffers.
    R_ClearClipSegs();
    R_ClearDrawSegs();
    R_ClearPlanes();
    R_ClearSprites();

    // check for new console commands.
    R_NetUpdate();

    // (HW TEST SAMPLE's parts: the walk and its walls, the planes, the
    // things; R_RenderSegLoop's columns are "walls".)
    const platform::PhaseScope phase(platform::Phase::Tree);

    // The head node is the last node output.
    R_RenderBSPNode(P_Level().nodes.size() - 1);

    // Check for new console commands.
    R_NetUpdate();

    // (floorsetup: the planes' rows' distances, steps and light; floors:
    // drawing them.)
    platform::setPhase(platform::Phase::FloorSetup);
    R_DrawPlanes();

    // Check for new console commands.
    R_NetUpdate();

    platform::setPhase(platform::Phase::Sprites);
    R_DrawMasked();

    // Check for new console commands.
    R_NetUpdate();
}

// A game's, gone with it (core/per_game.h).
PER_GAME(centerx, scalelight, basecolfunc, centerxfrac, centeryfrac, detailshift, fuzzcolfunc,
         transcolfunc, viewangletox, xtoviewangle, view_internal::g_view,
         validcount_internal::g_validcount, zlight, centery, colfunc, sscount, spanfunc, clipangle,
         framecount, scalelightfixed, setblocks, setdetail);

} // namespace engine
