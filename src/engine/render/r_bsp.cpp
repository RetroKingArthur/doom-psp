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
//	BSP traversal, handling of LineSegs for rendering.
//
//-----------------------------------------------------------------------------


#include <cstdint>
#include "platform/Platform.h"
#include "core/doomdef.h"
#include "core/per_game.h"

#include "core/m_bbox.h"

#include "sys/i_system.h"

#include "render/r_main.h"
#include "render/r_plane.h"
#include "render/r_things.h"

// State.
#include "core/doomstat.h"
#include "render/r_state.h"
#include "render/r_internal.h"

#include "render/r_boom.h"
#include "play/p_rules.h"

#include <cstddef>
#include <vector>

namespace engine {


//#include "render/r_local.h"


seg_t* curline;
side_t* sidedef;
line_t* linedef;
sector_t* frontsector;
sector_t* backsector;

// The original games' MAXDRAWSEGS; Boom maps get more (R_GrowDrawSegs).
static std::vector<drawseg_t> g_drawsegs(MAXDRAWSEGS);
drawseg_t* drawsegs = g_drawsegs.data();
drawseg_t* ds_p;

int R_DrawSegCapacity()
{
    return static_cast<int>(g_drawsegs.size());
}

void R_GrowDrawSegs()
{
    const std::ptrdiff_t used = ds_p - drawsegs;
    g_drawsegs.resize(g_drawsegs.size() * 2);
    drawsegs = g_drawsegs.data();
    ds_p = drawsegs + used;
}


void R_StoreWallRange(int start, int stop);


//
// R_ClearDrawSegs
//
void R_ClearDrawSegs()
{
    ds_p = drawsegs;
}


//
// ClipWallSegment
// Clips the given range of columns
// and includes it in the new clip list.
//
struct cliprange_t
{
    int first;
    int last;
};


constexpr auto MAXSEGS = 32;

// newend is one past the last valid seg
static cliprange_t* newend;
static cliprange_t solidsegs[MAXSEGS];


//
// R_ClipSolidWallSegment
// Does handle solid walls,
//  e.g. single sided LineDefs (middle texture)
//  that entirely block the view.
//
static void R_ClipSolidWallSegment(int first, int last)
{
    cliprange_t* next;
    cliprange_t* start;

    // Find the first range that touches the range
    //  (adjacent pixels are touching).
    start = solidsegs;
    while (start->last < first - 1)
        start++;

    if (first < start->first) {
        if (last < start->first - 1) {
            // Post is entirely visible (above start),
            //  so insert a new clippost.
            R_StoreWallRange(first, last);
            next = newend;
            newend++;

            while (next != start) {
                *next = *(next - 1);
                next--;
            }
            next->first = first;
            next->last = last;
            return;
        }

        // There is a fragment above *start.
        R_StoreWallRange(first, start->first - 1);
        // Now adjust the clip size.
        start->first = first;
    }

    // Bottom contained in start?
    if (last <= start->last)
        return;

    next = start;
    while (last >= (next + 1)->first - 1) {
        // There is a fragment between two posts.
        R_StoreWallRange(next->last + 1, (next + 1)->first - 1);
        next++;

        if (last <= next->last) {
            // Bottom is contained in next.
            // Adjust the clip size.
            start->last = next->last;
            goto crunch;
        }
    }

    // There is a fragment after *next.
    R_StoreWallRange(next->last + 1, last);
    // Adjust the clip size.
    start->last = last;

    // Remove start+1 to next from the clip list,
    // because start now covers their area.
crunch:
    if (next == start) {
        // Post just extended past the bottom of one post.
        return;
    }


    while (next++ != newend) {
        // Remove a post.
        *++start = *next;
    }

    newend = start + 1;
}


//
// R_ClipPassWallSegment
// Clips the given range of columns,
//  but does not includes it in the clip list.
// Does handle windows,
//  e.g. LineDefs with upper and lower texture.
//
static void R_ClipPassWallSegment(int first, int last)
{
    cliprange_t* start;

    // Find the first range that touches the range
    //  (adjacent pixels are touching).
    start = solidsegs;
    while (start->last < first - 1)
        start++;

    if (first < start->first) {
        if (last < start->first - 1) {
            // Post is entirely visible (above start).
            R_StoreWallRange(first, last);
            return;
        }

        // There is a fragment above *start.
        R_StoreWallRange(first, start->first - 1);
    }

    // Bottom contained in start?
    if (last <= start->last)
        return;

    while (last >= (start + 1)->first - 1) {
        // There is a fragment between two posts.
        R_StoreWallRange(start->last + 1, (start + 1)->first - 1);
        start++;

        if (last <= start->last)
            return;
    }

    // There is a fragment after *next.
    R_StoreWallRange(start->last + 1, last);
}


//
// R_ClearClipSegs
//
// The angles from the view to the vertexes seen, as R_PointToAngle gives
// them (a divide each): a subsector's segs go round it, each one's end the
// next one's start, so most are asked twice. Kept for the view being drawn,
// a few at a time, by the vertex's address. (A view's number tells them
// apart: a game's vertexes freed, an old one at the same place is not the
// view's. Not a game's: the number only goes up.)
namespace {
struct VertexAngle
{
    const vertex_t* vertex = nullptr;
    unsigned view = 0;
    angle_t angle = 0;
};
constexpr std::size_t kVertexAngles = 64; // (a power of two)
VertexAngle g_vertexAngles[kVertexAngles];
unsigned g_angleView = 0;

angle_t vertexAngle(const vertex_t* v)
{
    VertexAngle& kept = g_vertexAngles[(reinterpret_cast<std::uintptr_t>(v) / sizeof(vertex_t)) &
                                       (kVertexAngles - 1)];
    if (kept.vertex != v || kept.view != g_angleView) {
        kept.vertex = v;
        kept.view = g_angleView;
        kept.angle = R_PointToAngle(v->x, v->y);
    }
    return kept.angle;
}
} // namespace

void R_ClearClipSegs()
{
    ++g_angleView; // (a view begins: R_RenderPlayerView)
    solidsegs[0].first = -0x7fffffff;
    solidsegs[0].last = -1;
    solidsegs[1].first = R_View().viewwidth;
    solidsegs[1].last = 0x7fffffff;
    newend = solidsegs + 2;
}

//
// R_AddLine
// Clips the given segment
// and adds any visible pieces to the line list.
//
static void R_AddLine(seg_t* line)
{
    const platform::PhaseScope phase(platform::Phase::WallAngle); // (HW TEST SAMPLE's)
    int x1;
    int x2;
    angle_t angle1;
    angle_t angle2;
    angle_t span;
    angle_t tspan;

    curline = line;

    // OPTIMIZE: quickly reject orthogonal back sides.
    angle1 = vertexAngle(line->v1);
    angle2 = vertexAngle(line->v2);

    // Clip to view edges.
    // OPTIMIZE: make constant out of 2*clipangle (FIELDOFVIEW).
    span = angle1 - angle2;

    // Back side? I.e. backface culling?
    if (span >= ANG180)
        return;

    // Global angle needed by segcalc.
    rw_angle1 = angle1;
    angle1 -= R_View().view.angle;
    angle2 -= R_View().view.angle;

    tspan = angle1 + clipangle;
    if (tspan > 2 * clipangle) {
        tspan -= 2 * clipangle;

        // Totally off the left edge?
        if (tspan >= span)
            return;

        angle1 = clipangle;
    }
    tspan = clipangle - angle2;
    if (tspan > 2 * clipangle) {
        tspan -= 2 * clipangle;

        // Totally off the left edge?
        if (tspan >= span)
            return;
        angle2 = -clipangle;
    }

    // The seg is in the view range,
    // but not necessarily visible.
    angle1 = (angle1 + ANG90) >> ANGLETOFINESHIFT;
    angle2 = (angle2 + ANG90) >> ANGLETOFINESHIFT;
    x1 = viewangletox[angle1];
    x2 = viewangletox[angle2];

    // Does not cross a pixel?
    if (x1 == x2)
        return;

    backsector = line->backsector;
    if (backsector && P_Rules().boom) {
        static sector_t tempsec;
        backsector = R_FakeFlat(backsector, &tempsec, nullptr, nullptr, true);
    }

    // Single sided line?
    if (!backsector)
        goto clipsolid;

    // Closed door.
    if (backsector->ceilingheight <= frontsector->floorheight ||
        backsector->floorheight >= frontsector->ceilingheight)
        goto clipsolid;

    // Window.
    if (backsector->ceilingheight != frontsector->ceilingheight ||
        backsector->floorheight != frontsector->floorheight)
        goto clippass;

    // Reject empty lines used for triggers
    //  and special events.
    // Identical floor and ceiling on both sides,
    // identical light levels on both sides,
    // and no middle texture.
    // (Boom: also the flats' scrolling, light from other sectors and skies;
    // ID24: tints, turned flats, flats' skies. All the same on the
    // original games' maps.)
    if (backsector->ceilingpic == frontsector->ceilingpic &&
        backsector->floorpic == frontsector->floorpic &&
        backsector->lightlevel == frontsector->lightlevel && curline->sidedef->midtexture == 0 &&
        backsector->floor_xoffs == frontsector->floor_xoffs &&
        backsector->floor_yoffs == frontsector->floor_yoffs &&
        backsector->ceiling_xoffs == frontsector->ceiling_xoffs &&
        backsector->ceiling_yoffs == frontsector->ceiling_yoffs &&
        backsector->floorlightsec == frontsector->floorlightsec &&
        backsector->ceilinglightsec == frontsector->ceilinglightsec &&
        backsector->skyline == frontsector->skyline && backsector->tint == frontsector->tint &&
        backsector->floor_rotation == frontsector->floor_rotation &&
        backsector->ceiling_rotation == frontsector->ceiling_rotation &&
        backsector->floorsky == frontsector->floorsky &&
        backsector->ceilingsky == frontsector->ceilingsky) {
        return;
    }


clippass:
    R_ClipPassWallSegment(x1, x2 - 1);
    return;

clipsolid:
    R_ClipSolidWallSegment(x1, x2 - 1);
}


//
// R_CheckBBox
// Checks BSP node/subtree bounding box.
// Returns true
//  if some part of the bbox might be visible.
//
static int checkcoord[12][4] = {{3, 0, 2, 1}, {3, 0, 2, 0}, {3, 1, 2, 0}, {0},
                                {2, 0, 2, 1}, {0, 0, 0, 0}, {3, 1, 3, 0}, {0},
                                {2, 0, 3, 1}, {2, 1, 3, 1}, {2, 1, 3, 0}};


static boolean R_CheckBBox(fixed_t* bspcoord)
{
    const platform::PhaseScope phase(platform::Phase::TreeBox); // (HW TEST SAMPLE's)
    int boxx;
    int boxy;
    int boxpos;

    fixed_t x1;
    fixed_t y1;
    fixed_t x2;
    fixed_t y2;

    angle_t angle1;
    angle_t angle2;
    angle_t span;
    angle_t tspan;

    cliprange_t* start;

    int sx1;
    int sx2;

    // Find the corners of the box
    // that define the edges from current viewpoint.
    if (R_View().view.x <= bspcoord[BOXLEFT])
        boxx = 0;
    else if (R_View().view.x < bspcoord[BOXRIGHT])
        boxx = 1;
    else
        boxx = 2;

    if (R_View().view.y >= bspcoord[BOXTOP])
        boxy = 0;
    else if (R_View().view.y > bspcoord[BOXBOTTOM])
        boxy = 1;
    else
        boxy = 2;

    boxpos = (boxy << 2) + boxx;
    if (boxpos == 5)
        return true;

    x1 = bspcoord[checkcoord[boxpos][0]];
    y1 = bspcoord[checkcoord[boxpos][1]];
    x2 = bspcoord[checkcoord[boxpos][2]];
    y2 = bspcoord[checkcoord[boxpos][3]];

    // check clip list for an open space
    angle1 = R_PointToAngle(x1, y1) - R_View().view.angle;
    angle2 = R_PointToAngle(x2, y2) - R_View().view.angle;

    span = angle1 - angle2;

    // Sitting on a line?
    if (span >= ANG180)
        return true;

    tspan = angle1 + clipangle;

    if (tspan > 2 * clipangle) {
        tspan -= 2 * clipangle;

        // Totally off the left edge?
        if (tspan >= span)
            return false;

        angle1 = clipangle;
    }
    tspan = clipangle - angle2;
    if (tspan > 2 * clipangle) {
        tspan -= 2 * clipangle;

        // Totally off the left edge?
        if (tspan >= span)
            return false;

        angle2 = -clipangle;
    }


    // Find the first clippost
    //  that touches the source post
    //  (adjacent pixels are touching).
    angle1 = (angle1 + ANG90) >> ANGLETOFINESHIFT;
    angle2 = (angle2 + ANG90) >> ANGLETOFINESHIFT;
    sx1 = viewangletox[angle1];
    sx2 = viewangletox[angle2];

    // Does not cross a pixel.
    if (sx1 == sx2)
        return false;
    sx2--;

    start = solidsegs;
    while (start->last < sx2)
        start++;

    if (sx1 >= start->first && sx2 <= start->last) {
        // The clippost contains the new span.
        return false;
    }

    return true;
}


//
// R_Subsector
// Determine floor/ceiling planes.
// Add sprites of things in sector.
// Draw one or more line segments.
//
static void R_Subsector(int num)
{
    int count;
    seg_t* line;
    subsector_t* sub;

#ifdef RANGECHECK
    if (num >= P_Level().subsectors.size())
        I_Error("R_Subsector: ss %i with numss = %i", num, P_Level().subsectors.size());
#endif

    sscount++;
    sub = &P_Level().subsectors[num];
    frontsector = sub->sector;
    count = sub->numlines;
    line = &P_Level().segs[sub->firstline];

    // Boom maps: the sector as drawn (fake floors, plane lights, skies).
    int floorlight = frontsector->lightlevel;
    int ceilinglight = frontsector->lightlevel;
    int floorpic = frontsector->floorpic;
    int ceilingpic = frontsector->ceilingpic;
    if (P_Rules().boom) {
        static sector_t tempsec;
        const int skyline = frontsector->skyline;
        frontsector = R_FakeFlat(frontsector, &tempsec, &floorlight, &ceilinglight, false);
        floorpic = frontsector->floorpic;
        ceilingpic = frontsector->ceilingpic;
        if (skyline != -1) {
            if (floorpic == R_Data().skyflatnum)
                floorpic = PL_SKYFLAT | skyline;
            if (ceilingpic == R_Data().skyflatnum)
                ceilingpic = PL_SKYFLAT | skyline;
        }
    }
    // ID24: a flat drawn as a sky of its own.
    if (floorpic == R_Data().skyflatnum && frontsector->floorsky >= 0)
        floorpic = PL_SKYFLAT | PL_SKYTEXTURE | frontsector->floorsky;
    if (ceilingpic == R_Data().skyflatnum && frontsector->ceilingsky >= 0)
        ceilingpic = PL_SKYFLAT | PL_SKYTEXTURE | frontsector->ceilingsky;

    if (frontsector->floorheight < R_View().view.z) {
        floorplane = R_FindPlane(frontsector->floorheight, floorpic, floorlight,
                                 frontsector->floor_xoffs, frontsector->floor_yoffs,
                                 R_SectorColormap(frontsector), frontsector->floor_rotation);
    } else
        floorplane = nullptr;

    if (frontsector->ceilingheight > R_View().view.z ||
        frontsector->ceilingpic == R_Data().skyflatnum) {
        ceilingplane = R_FindPlane(frontsector->ceilingheight, ceilingpic, ceilinglight,
                                   frontsector->ceiling_xoffs, frontsector->ceiling_yoffs,
                                   R_SectorColormap(frontsector), frontsector->ceiling_rotation);
    } else
        ceilingplane = nullptr;

    // (Once per real sector; Boom lights things between floor and ceiling.)
    R_AddSprites(sub->sector,
                 P_Rules().boom ? (floorlight + ceilinglight) / 2 : frontsector->lightlevel);

    while (count--) {
        R_AddLine(line);
        line++;
    }
}


//
// RenderBSPNode
// Renders all subsectors below a given node,
//  traversing subtree recursively.
// Just call with BSP root.
void R_RenderBSPNode(int bspnum)
{
    node_t* bsp;
    int side;

    // Found a subsector?
    if (bspnum & NF_SUBSECTOR) {
        if (bspnum == -1)
            R_Subsector(0);
        else
            R_Subsector(bspnum & (~NF_SUBSECTOR));
        return;
    }

    bsp = &P_Level().nodes[bspnum];

    // Decide which side the view point is on.
    side = R_PointOnSide(R_View().view.x, R_View().view.y, bsp);

    // Recursively divide front space. (DRAW DISTANCE: not past it.)
    fixed_t box[4];
    if (viewdistance.fadeFar) [[unlikely]] {
        P_NodeBox(bspnum, side, box);
        if (!R_BoxBeyondDistance(box))
            R_RenderBSPNode(bsp->children[side]);
    } else
        R_RenderBSPNode(bsp->children[side]);

    // Possibly divide back space.
    P_NodeBox(bspnum, side ^ 1, box);
    if (R_CheckBBox(box) && (!viewdistance.fadeFar || !R_BoxBeyondDistance(box)))
        R_RenderBSPNode(bsp->children[side ^ 1]);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(backsector, frontsector, ds_p, curline, linedef, sidedef, newend, solidsegs);
PER_GAME_REMADE([] {
    std::vector<drawseg_t>(MAXDRAWSEGS).swap(g_drawsegs);
    drawsegs = g_drawsegs.data();
});

} // namespace engine
