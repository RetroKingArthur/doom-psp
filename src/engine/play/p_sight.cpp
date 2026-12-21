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
//	LineOfSight/Visibility checks, uses REJECT Lookup Table.
//
//-----------------------------------------------------------------------------

#include "core/doomdef.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "game/d_perf.h"
#include "platform/Platform.h"

#include "sys/i_system.h"
#include "play/p_local.h"

// State.
#include "render/r_state.h"

namespace engine {


//
// P_CheckSight
//
static fixed_t sightzstart; // eye z of looker
fixed_t topslope;
fixed_t bottomslope; // slopes to top and bottom of target

static divline_t strace; // from t1 to t2
static fixed_t t2x;
static fixed_t t2y;

static int sightcounts[2];

// Each line's ends, packed: the trace reads only these of a line it does
// not cross (most of those it meets), not the line and its two vertices
// spread through memory. The level's (PU_LEVEL; made by P_InitSight).
struct SightLine
{
    fixed_t x1, y1, x2, y2;
};
static SightLine* g_sightLines = nullptr;

// Each seg's line's number, in the segs' order: what the trace reads of a
// seg it meets (4 bytes, in order), the seg itself only for a line it
// crosses.
static int* g_segLines = nullptr;

// Each node's partition and children, packed: what the trace reads of it
// (not its children's boxes), 24 bytes where the node is 56. (The 3D
// view's walk reads them too: P_PackedNodes.)
using SightNode = PackedNode;
static SightNode* g_sightNodes = nullptr;

const PackedNode* P_PackedNodes()
{
    return g_sightNodes;
}

const fixed_t* P_LineEnds(int line)
{
    return &g_sightLines[line].x1;
}

void P_InitSight()
{
    const auto& lines = P_Level().lines;
    g_sightLines = nullptr;
    g_sightNodes = nullptr;
    g_segLines = nullptr;
    const auto& segs = P_Level().segs;
    if (segs.size() > 0) {
        Z_NewArray<int>(static_cast<std::size_t>(segs.size()), PU_LEVEL, &g_segLines);
        for (int i = 0; i < segs.size(); ++i)
            g_segLines[i] = static_cast<int>(segs[i].linedef - P_Level().lines.begin());
    }
    const auto& nodes = P_Level().nodes;
    if (nodes.size() > 0) {
        Z_NewArray<SightNode>(static_cast<std::size_t>(nodes.size()), PU_LEVEL, &g_sightNodes);
        for (int i = 0; i < nodes.size(); ++i)
            g_sightNodes[i] = {nodes[i].x,
                               nodes[i].y,
                               nodes[i].dx,
                               nodes[i].dy,
                               {nodes[i].children[0], nodes[i].children[1]}};
    }
    if (lines.size() == 0)
        return;
    Z_NewArray<SightLine>(static_cast<std::size_t>(lines.size()), PU_LEVEL, &g_sightLines);
    for (int i = 0; i < lines.size(); ++i)
        g_sightLines[i] = {lines[i].v1->x, lines[i].v1->y, lines[i].v2->x, lines[i].v2->y};
}


//
// P_DivlineSide
// Returns side 0 (front), 1 (back), or 2 (on).
//
static int P_DivlineSide(fixed_t x, fixed_t y, divline_t* node)
{
    fixed_t dx;
    fixed_t dy;
    fixed_t left;
    fixed_t right;

    if (!node->dx) {
        if (x == node->x)
            return 2;

        if (x <= node->x)
            return node->dy > 0;

        return node->dy < 0;
    }

    if (!node->dy) {
        if (x == node->y)
            return 2;

        if (y <= node->y)
            return node->dx < 0;

        return node->dx > 0;
    }

    dx = (x - node->x);
    dy = (y - node->y);

    left = (node->dy >> FRACBITS) * (dx >> FRACBITS);
    right = (dy >> FRACBITS) * (node->dx >> FRACBITS);

    if (right < left)
        return 0; // front side

    if (left == right)
        return 2;
    return 1; // back side
}


// P_DivlineSide(x, y, &strace), for the many points a check tests against
// its trace: the trace's parts, its shifted deltas too, read once (into
// registers) by whoever tests, not at every point.
struct TraceSide
{
    fixed_t x, y, dx, dy;
    fixed_t dxHigh, dyHigh; // dx, dy >> FRACBITS

    explicit TraceSide(const divline_t& d)
        : x(d.x), y(d.y), dx(d.dx), dy(d.dy), dxHigh(d.dx >> FRACBITS), dyHigh(d.dy >> FRACBITS)
    {}

    int of(fixed_t px, fixed_t py) const
    {
        if (!dx) {
            if (px == x)
                return 2;
            if (px <= x)
                return dy > 0;
            return dy < 0;
        }
        if (!dy) {
            if (px == y) // (vanilla's: x against y)
                return 2;
            if (py <= y)
                return dx < 0;
            return dx > 0;
        }
        const fixed_t left = dyHigh * ((px - x) >> FRACBITS);
        const fixed_t right = ((py - y) >> FRACBITS) * dxHigh;
        if (right < left)
            return 0; // front side
        if (left == right)
            return 2;
        return 1; // back side
    }
};

//
// P_InterceptVector2
// Returns the fractional intercept point
// along the first divline.
// This is only called by the addthings and addlines traversers.
//
static fixed_t P_InterceptVector2(divline_t* v2, divline_t* v1)
{
    fixed_t frac;
    fixed_t num;
    fixed_t den;

    den = FixedMul(v1->dy >> 8, v2->dx) - FixedMul(v1->dx >> 8, v2->dy);

    if (den == 0)
        return 0;
    //	I_Error ("P_InterceptVector: parallel");

    num = FixedMul((v1->x - v2->x) >> 8, v1->dy) + FixedMul((v2->y - v1->y) >> 8, v1->dx);
    frac = FixedDiv(num, den);

    return frac;
}

//
// P_CrossSubsector
// Returns true
//  if strace crosses the given subsector successfully.
//
static boolean P_CrossSubsector(int num)
{
    seg_t* seg;
    const line_t* line;
    int s1;
    int s2;
    int count;
    subsector_t* sub;
    sector_t* front;
    sector_t* back;
    fixed_t opentop;
    fixed_t openbottom;
    divline_t divl;
    fixed_t frac;
    fixed_t slope;

#ifdef RANGECHECK
    if (num >= P_Level().subsectors.size())
        I_Error("P_CrossSubsector: ss %i with numss = %i", num, P_Level().subsectors.size());
#endif

    sub = &P_Level().subsectors[num];

    // check lines
    count = sub->numlines;
    seg = &P_Level().segs[sub->firstline];
    const int* lineOf = g_segLines + sub->firstline;
    const TraceSide trace(strace);

    for (; count; seg++, count--) {
        // (Vanilla skipped a line met before in this trace, its other side,
        // by validcount. Met again it settles nothing new: the same test,
        // the same intercept, the same slopes, as the two sides' sectors
        // count alike. So no mark: fewer reads of memory than it saved.)
        const SightLine& ends = g_sightLines[*lineOf++];
        s1 = trace.of(ends.x1, ends.y1);
        s2 = trace.of(ends.x2, ends.y2);

        // line isn't crossed?
        if (s1 == s2)
            continue;

        line = seg->linedef; // (the seg read only now: its line is crossed)
        divl.x = ends.x1;
        divl.y = ends.y1;
        divl.dx = ends.x2 - ends.x1;
        divl.dy = ends.y2 - ends.y1;
        s1 = P_DivlineSide(strace.x, strace.y, &divl);
        s2 = P_DivlineSide(t2x, t2y, &divl);

        // line isn't crossed?
        if (s1 == s2)
            continue;

        // stop because it is not two sided anyway
        // might do this after updating validcount?
        if (!(line->flags & ML_TWOSIDED))
            return false;

        // crosses a two sided line
        front = seg->frontsector;
        back = seg->backsector;

        // no wall to block sight with?
        if (front->floorheight == back->floorheight && front->ceilingheight == back->ceilingheight)
            continue;

        // possible occluder
        // because of ceiling height differences
        if (front->ceilingheight < back->ceilingheight)
            opentop = front->ceilingheight;
        else
            opentop = back->ceilingheight;

        // because of ceiling height differences
        if (front->floorheight > back->floorheight)
            openbottom = front->floorheight;
        else
            openbottom = back->floorheight;

        // quick test for totally closed doors
        if (openbottom >= opentop)
            return false; // stop

        frac = P_InterceptVector2(&strace, &divl);

        if (front->floorheight != back->floorheight) {
            slope = FixedDiv(openbottom - sightzstart, frac);
            if (slope > bottomslope)
                bottomslope = slope;
        }

        if (front->ceilingheight != back->ceilingheight) {
            slope = FixedDiv(opentop - sightzstart, frac);
            if (slope < topslope)
                topslope = slope;
        }

        if (topslope <= bottomslope)
            return false; // stop
    }
    // passed the subsector ok
    return true;
}


//
// P_CrossBSPNode
// Returns true
//  if strace crosses the given node successfully.
//
static boolean P_CrossBSPNode(int bspnum)
{
    // (A side the line stays in, and the ending side's crossing, are the
    // last thing done: a loop, not a call.)
    for (;;) {
        if (bspnum & NF_SUBSECTOR) {
            if (bspnum == -1)
                return P_CrossSubsector(0);
            else
                return P_CrossSubsector(bspnum & (~NF_SUBSECTOR));
        }

        const SightNode* bsp = &g_sightNodes[bspnum];

        // decide which side the start point is on
        divline_t partition{bsp->x, bsp->y, bsp->dx, bsp->dy};
        int side = P_DivlineSide(strace.x, strace.y, &partition);
        if (side == 2)
            side = 0; // an "on" should cross both sides

        // Both ends on one side: the line stays there; down it, no call.
        // (The same nodes in the same order as crossing that side and then
        // finding the other untouched.)
        if (side == P_DivlineSide(t2x, t2y, &partition)) {
            bspnum = bsp->children[side];
            continue;
        }

        // Across the partition: the starting side first, then the ending
        // one.
        if (!P_CrossBSPNode(bsp->children[side]))
            return false;
        bspnum = bsp->children[side ^ 1];
    }
}


//
// P_CheckSight
// Returns true
//  if a straight line between t1 and t2 is unobstructed.
// Uses REJECT.
//
static boolean checkSight(mobj_t* t1, mobj_t* t2);

// (Timed for the FPS counter's log when it is on.)
boolean P_CheckSight(mobj_t* t1, mobj_t* t2)
{
    const platform::PhaseScope phase(platform::Phase::Sight);
    if (!PERF_Measuring())
        return checkSight(t1, t2);
    const std::uint64_t start = platform::system().microseconds();
    const unsigned tracedBefore = sightcounts[1];
    const boolean seen = checkSight(t1, t2);
    PERF_AddSight(static_cast<std::uint32_t>(platform::system().microseconds() - start),
                  sightcounts[1] != tracedBefore);
    return seen;
}

static boolean checkSight(mobj_t* t1, mobj_t* t2)
{
    int s1;
    int s2;
    int pnum;
    int bytenum;
    int bitnum;

    // First check for trivial rejection.

    // Determine subsector entries in REJECT table.
    s1 = (t1->subsector->sector - P_Level().sectors);
    s2 = (t2->subsector->sector - P_Level().sectors);
    pnum = s1 * P_Level().sectors.size() + s2;
    bytenum = pnum >> 3;
    bitnum = 1 << (pnum & 7);

    // Check in REJECT table (none: nothing rejected).
    if (rejectmatrix && (rejectmatrix[bytenum] & bitnum)) {
        sightcounts[0]++;

        // can't possibly be connected
        return false;
    }

    // An unobstructed LOS is possible.
    // Now look from eyes of t1 to any part of t2.
    sightcounts[1]++;

    R_NewValidCount();

    sightzstart = t1->z + t1->height - (t1->height >> 2);
    topslope = (t2->z + t2->height) - sightzstart;
    bottomslope = (t2->z) - sightzstart;

    strace.x = t1->x;
    strace.y = t1->y;
    t2x = t2->x;
    t2y = t2->y;
    strace.dx = t2->x - t1->x;
    strace.dy = t2->y - t1->y;

    // the head node is the last node output
    return P_CrossBSPNode(P_Level().nodes.size() - 1);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(bottomslope, topslope, sightcounts, sightzstart, t2x, t2y, strace, g_sightLines,
         g_sightNodes, g_segLines);

} // namespace engine
