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

#include <algorithm>
#include <cstdint>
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

static int sightcounts[3]; // settled by REJECT, traced, settled by a wall remembered

// The line a trace last stopped at (P_CrossSubsector's false), for the
// remembered walls below.
static int g_sightStopper = -1;

// Walls remembered: a check that ended blocked keeps its ray's two ends and
// the line that stopped it. The same ray asked again (a looker and a target
// that have not moved: monsters waiting, a player standing) tests that line
// first; blocking it on its own, with the whole height the target spans, it
// blocks inside the trace too (there the heights left can only be fewer),
// and the answer is the trace's without the trace. Not blocking (a door
// opened, a lift moved, a looker risen): the trace, as ever. Only blocked
// answers are taken from it: what is seen is always traced.
struct RememberedWall
{
    fixed_t x1, y1, x2, y2; // the ray (looker, target)
    int line;               // -1: none
};
constexpr int kRememberedBits = 10; // 1,024 rays: 20 KB
static RememberedWall g_remembered[1 << kRememberedBits];

static RememberedWall& rememberedFor(fixed_t x1, fixed_t y1, fixed_t x2, fixed_t y2)
{
    // (The ends mixed, multiplied by the golden ratio's fraction: rows of
    // monsters a few units apart spread over the whole table.)
    std::uint32_t h = static_cast<std::uint32_t>(x1) ^ (static_cast<std::uint32_t>(y1) * 31u) ^
                      (static_cast<std::uint32_t>(x2) * 131u) ^
                      (static_cast<std::uint32_t>(y2) * 1031u);
    h *= 2654435769u;
    return g_remembered[h >> (32 - kRememberedBits)];
}

// Answers kept: a check's answer is the trace's along its ray (looker's eye
// to target), from the eye's height to the target's top and bottom, through
// the sectors' floors and ceilings (lines never change). The same ray and
// heights asked again with no floor or ceiling moved since anywhere
// (g_sectorsMoved: T_MovePlane, a save loaded, a level begun): the same
// answer, seen or not, without the trace. A looker and a target that have
// not moved (monsters waiting, a player standing) ask it each tic.
struct KeptSight
{
    fixed_t x1, y1, x2, y2; // the ray
    fixed_t eye, top, bottom;
    unsigned moved; // g_sectorsMoved when answered (0: none kept)
    bool seen;
};
static KeptSight g_kept[1 << kRememberedBits]; // 1,024 rays: 36 KB
static unsigned g_sectorsMoved = 1;

void P_SectorsMoved()
{
    ++g_sectorsMoved;
}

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

const PackedNode* P_PackedNodes()
{
    return P_Level().nodes.size() > 0 ? &P_Level().nodes[0] : nullptr;
}

// A line's ends: from the packed copy, or (none: a zone short of room) from
// its vertices, the same numbers.
static SightLine endsOf(int line)
{
    if (g_sightLines)
        return g_sightLines[line];
    const line_t& l = P_Level().lines[line];
    return {l.v1->x, l.v1->y, l.v2->x, l.v2->y};
}

void P_LineEnds(int line, fixed_t ends[4])
{
    const SightLine e = endsOf(line);
    ends[0] = e.x1;
    ends[1] = e.y1;
    ends[2] = e.x2;
    ends[3] = e.y2;
}

void P_InitSight()
{
    // (Another level's lines: none of them remembered, no answer kept.)
    for (RememberedWall& r : g_remembered)
        r.line = -1;
    P_SectorsMoved();
    const auto& lines = P_Level().lines;
    g_sightLines = nullptr;
    g_segLines = nullptr;
    const auto& segs = P_Level().segs;
    // The packed copies (the lines' ends, the segs' lines: what a trace
    // reads, in order) where the zone has room for them and 2 MB to spare
    // after (else read from the lines: the same, slower; a PSP-1000's 32 MB
    // with the biggest maps).
    constexpr int kSpare = 2 * 1024 * 1024;
    const long copies = static_cast<long>(segs.size()) * static_cast<long>(sizeof(int)) +
                        static_cast<long>(lines.size()) * static_cast<long>(sizeof(SightLine));
    if (Z_FreeMemory() - copies < kSpare) {
        I_Printf("P_InitSight: %ld KiB of packed lines left out (the zone short of room)\n",
                 copies / 1024);
        return;
    }
    if (segs.size() > 0) {
        Z_NewArray<int>(static_cast<std::size_t>(segs.size()), PU_LEVEL, &g_segLines);
        for (int i = 0; i < segs.size(); ++i)
            g_segLines[i] = static_cast<int>(segs[i].linedef - P_Level().lines.begin());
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
    const int* lineOf = g_segLines ? g_segLines + sub->firstline : nullptr;
    // (The line crossed's number: from the packed copy, or from the line.)
    auto lineNum = [&lineOf, &line] {
        return lineOf ? lineOf[-1] : static_cast<int>(line - P_Level().lines.begin());
    };
    const TraceSide trace(strace);

    for (; count; seg++, count--) {
        // (Vanilla skipped a line met before in this trace, its other side,
        // by validcount. Met again it settles nothing new: the same test,
        // the same intercept, the same slopes, as the two sides' sectors
        // count alike. So no mark: fewer reads of memory than it saved.)
        const SightLine ends = lineOf ? g_sightLines[*lineOf++]
                                      : SightLine{seg->linedef->v1->x, seg->linedef->v1->y,
                                                  seg->linedef->v2->x, seg->linedef->v2->y};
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
        if (!(line->flags & ML_TWOSIDED)) {
            g_sightStopper = lineNum();
            return false;
        }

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
        if (openbottom >= opentop) {
            g_sightStopper = lineNum();
            return false; // stop
        }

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

        if (topslope <= bottomslope) {
            g_sightStopper = lineNum();
            return false; // stop
        }
    }
    // passed the subsector ok
    return true;
}


// Whether line `num`, crossed by the trace, blocks it on its own: with the
// trace's whole height (topslope, bottomslope as the check begins), the
// tests P_CrossSubsector makes of a line it crosses, in its order. (The
// opening is the same from either side: the line's sectors for a seg's.)
static bool blocksAlone(int num)
{
    const line_t& line = P_Level().lines[num];
    if (!(line.flags & ML_TWOSIDED))
        return true;
    const sector_t* front = line.frontsector;
    const sector_t* back = line.backsector;
    if (!front || !back)
        return false; // (not to be settled here: the trace)
    if (front->floorheight == back->floorheight && front->ceilingheight == back->ceilingheight)
        return false;
    const fixed_t opentop = std::min(front->ceilingheight, back->ceilingheight);
    const fixed_t openbottom = std::max(front->floorheight, back->floorheight);
    if (openbottom >= opentop)
        return true;
    const SightLine ends = endsOf(num);
    divline_t divl{ends.x1, ends.y1, ends.x2 - ends.x1, ends.y2 - ends.y1};
    const fixed_t frac = P_InterceptVector2(&strace, &divl);
    fixed_t top = topslope;
    fixed_t bottom = bottomslope;
    if (front->floorheight != back->floorheight)
        bottom = std::max(bottom, FixedDiv(openbottom - sightzstart, frac));
    if (front->ceilingheight != back->ceilingheight)
        top = std::min(top, FixedDiv(opentop - sightzstart, frac));
    return top <= bottom;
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

        const node_t* bsp = &P_Level().nodes[bspnum];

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
    const unsigned tracedBefore = sightcounts[1], rememberedBefore = sightcounts[2];
    const boolean seen = checkSight(t1, t2);
    PERF_AddSight(static_cast<std::uint32_t>(platform::system().microseconds() - start),
                  sightcounts[1] != tracedBefore, sightcounts[2] != rememberedBefore);
    return seen;
}

static boolean traceSight();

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

    // This very ray's answer, nothing moved since: the same.
    KeptSight& kept = g_kept[&rememberedFor(strace.x, strace.y, t2x, t2y) - g_remembered];
    if (kept.moved == g_sectorsMoved && kept.x1 == strace.x && kept.y1 == strace.y &&
        kept.x2 == t2x && kept.y2 == t2y && kept.eye == sightzstart && kept.top == topslope &&
        kept.bottom == bottomslope) {
        sightcounts[2]++;
        return kept.seen;
    }
    const boolean seen = traceSight();
    kept = {strace.x,    strace.y,       t2x,      t2y, sightzstart, topslope,
            bottomslope, g_sectorsMoved, seen != 0};
    return seen;
}

// The trace for checkSight's ray (strace, t2x/t2y, the slopes set).
static boolean traceSight()
{
    // A wall remembered for this very ray, still blocking on its own: the
    // trace's answer, blocked, without it.
    RememberedWall& remembered = rememberedFor(strace.x, strace.y, t2x, t2y);
    const bool same = remembered.line >= 0 && remembered.x1 == strace.x &&
                      remembered.y1 == strace.y && remembered.x2 == t2x && remembered.y2 == t2y;
    if (same && blocksAlone(remembered.line)) {
        sightcounts[2]++;
        return false;
    }

    // the head node is the last node output
    sightcounts[1]++;
    g_sightStopper = -1;
    if (P_CrossBSPNode(P_Level().nodes.size() - 1))
        return true;
    if (g_sightStopper >= 0)
        remembered = {strace.x, strace.y, t2x, t2y, g_sightStopper};
    return false;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(bottomslope, topslope, sightcounts, g_sightStopper, g_remembered, g_kept, g_sectorsMoved,
         sightzstart, t2x, t2y, strace, g_sightLines, g_segLines);

} // namespace engine
