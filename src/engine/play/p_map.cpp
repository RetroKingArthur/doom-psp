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
//	Movement, collision handling.
//	Shooting and aiming.
//
//-----------------------------------------------------------------------------

#include <cstdlib>
#include <cstring>

#include "core/deh_misc.h"
#include "core/per_game.h"
#include "core/m_bbox.h"
#include "core/m_random.h"
#include "sys/i_system.h"

#include "core/doomdef.h"
#include "play/p_local.h"
#include "play/p_predict.h"
#include "play/p_mbf.h"

#include "sound/s_sound.h"

// State.
#include "core/doomstat.h"
#include "render/r_state.h"
// Data.
#include "core/sounds.h"
#include "game/g_session.h"
#include "play/p_rules.h"

#include <vector>

namespace engine {


static fixed_t tmbbox[4];
static mobj_t* tmthing;
static int tmflags;
static fixed_t tmx;
static fixed_t tmy;


// If "floatok" true, move would be ok
// if within "tmfloorz - tmceilingz".
boolean floatok;

fixed_t tmfloorz;
static fixed_t tmceilingz;
static fixed_t tmdropoffz;

// keep track of the line that lowers the ceiling,
// so missiles don't explode against sky hack walls
line_t* ceilingline;

// keep track of special lines as they are hit,
// but don't process them until the move is proven valid

std::vector<line_t*> spechit(MAXSPECIALCROSS);
int numspechit;


//
// TELEPORT MOVE
//

//
// PIT_StompThing
//
static boolean PIT_StompThing(mobj_t* thing)
{
    fixed_t blockdist;

    if (!(thing->flags & MF_SHOOTABLE))
        return true;

    blockdist = thing->radius + tmthing->radius;

    if (abs(thing->x - tmx) >= blockdist || abs(thing->y - tmy) >= blockdist) {
        // didn't hit it
        return true;
    }

    // don't clip against self
    if (thing == tmthing)
        return true;

    // monsters don't stomp things except on boss level
    if (!tmthing->player && G_Session().gamemap != 30)
        return false;

    P_DamageMobj(thing, tmthing, tmthing, 10000);

    return true;
}


//
// P_TeleportMove
//
boolean P_TeleportMove(mobj_t* thing, fixed_t x, fixed_t y)
{
    int xl;
    int xh;
    int yl;
    int yh;
    int bx;
    int by;

    subsector_t* newsubsec;

    // kill anything occupying the position
    tmthing = thing;
    tmflags = thing->flags;

    tmx = x;
    tmy = y;

    tmbbox[BOXTOP] = y + tmthing->radius;
    tmbbox[BOXBOTTOM] = y - tmthing->radius;
    tmbbox[BOXRIGHT] = x + tmthing->radius;
    tmbbox[BOXLEFT] = x - tmthing->radius;

    newsubsec = R_PointInSubsector(x, y);
    ceilingline = nullptr;

    // The base floor/ceiling is from the subsector
    // that contains the point.
    // Any contacted lines the step closer together
    // will adjust them.
    tmfloorz = tmdropoffz = newsubsec->sector->floorheight;
    tmceilingz = newsubsec->sector->ceilingheight;

    R_NewValidCount();
    numspechit = 0;

    // stomp on any things contacted
    xl = (tmbbox[BOXLEFT] - P_Level().bmaporgx - MAXRADIUS) >> MAPBLOCKSHIFT;
    xh = (tmbbox[BOXRIGHT] - P_Level().bmaporgx + MAXRADIUS) >> MAPBLOCKSHIFT;
    yl = (tmbbox[BOXBOTTOM] - P_Level().bmaporgy - MAXRADIUS) >> MAPBLOCKSHIFT;
    yh = (tmbbox[BOXTOP] - P_Level().bmaporgy + MAXRADIUS) >> MAPBLOCKSHIFT;

    for (bx = xl; bx <= xh; bx++)
        for (by = yl; by <= yh; by++)
            if (!P_BlockThingsIterator(bx, by, PIT_StompThing))
                return false;

    // the move is ok,
    // so link the thing into its new position
    P_UnsetThingPosition(thing);

    thing->floorz = tmfloorz;
    thing->dropoffz = tmdropoffz;
    thing->ceilingz = tmceilingz;
    thing->x = x;
    thing->y = y;

    P_SetThingPosition(thing);

    return true;
}


//
// MOVEMENT ITERATOR FUNCTIONS
//


//
// PIT_CheckLine
// Adjusts tmfloorz and tmceilingz as lines are contacted
//
// The line that last blocked a move (MBF's bouncing things reflect off it).
line_t* blockline;

static boolean PIT_CheckLine(line_t* ld)
{
    if (tmbbox[BOXRIGHT] <= ld->bbox[BOXLEFT] || tmbbox[BOXLEFT] >= ld->bbox[BOXRIGHT] ||
        tmbbox[BOXTOP] <= ld->bbox[BOXBOTTOM] || tmbbox[BOXBOTTOM] >= ld->bbox[BOXTOP])
        return true;

    if (P_BoxOnLineSide(tmbbox, ld) != -1)
        return true;

    // A line has been hit

    // The moving thing's destination position will cross
    // the given line.
    // If this should not be allowed, return false.
    // If the line is special, keep track of it
    // to process later if the move is proven ok.
    // NOTE: specials are NOT sorted by order,
    // so two special lines that are only 8 pixels apart
    // could be crossed in either order.

    if (!ld->backsector) {
        blockline = ld;
        return false; // one sided line
    }

    // (MBF: bouncing things pass lines as missiles do.)
    if (!(tmthing->flags & (MF_MISSILE | MF_BOUNCES))) {
        if (ld->flags & ML_BLOCKING) {
            blockline = ld;
            return false; // explicitly blocking everything
        }

        // (MBF: not friendly monsters.)
        if (!tmthing->player && !(tmthing->flags & MF_FRIEND) && ld->flags & ML_BLOCKMONSTERS)
            return false; // block monsters only

        // MBF21: lines that block players, or monsters that walk.
        if (P_Rules().mbf21 && ((tmthing->player && (ld->flags & ML_BLOCKPLAYERS)) ||
                                (!tmthing->player && !(tmthing->flags & MF_FLOAT) &&
                                 (ld->flags & ML_BLOCKLANDMONSTERS))))
            return false;
    }

    // set openrange, opentop, openbottom
    P_LineOpening(ld);

    // adjust floor / ceiling heights
    if (opentop < tmceilingz) {
        tmceilingz = opentop;
        ceilingline = ld;
    }

    if (openbottom > tmfloorz)
        tmfloorz = openbottom;

    if (lowfloor < tmdropoffz)
        tmdropoffz = lowfloor;

    // if contacted a special line, add it to the list
    if (ld->special) {
        // (The original games overran their 8 here; Boom maps cross more.)
        if (numspechit == static_cast<int>(spechit.size()))
            spechit.push_back(ld);
        else
            spechit[numspechit] = ld;
        numspechit++;
    }

    return true;
}

//
// PIT_CheckThing
//
// Whether `target` is spared by a missile of `source`'s: the same thing
// type, or (MBF21) the same projectile group (the barons and knights'
// by default); a group of -1 spares no one.
static bool projectileImmune(const mobj_t* target, const mobj_t* source)
{
    const int group = mobjinfo[target->type].projectile_group;
    if (group == PG_GROUPLESS && target != source)
        return false;
    if (group == PG_DEFAULT)
        return source->type == target->type;
    return group == mobjinfo[source->type].projectile_group;
}

static boolean PIT_CheckThing(mobj_t* thing)
{
    fixed_t blockdist;
    boolean solid;
    int damage;

    if (!(thing->flags & (MF_SOLID | MF_SPECIAL | MF_SHOOTABLE | MF_TOUCHY)))
        return true;

    blockdist = thing->radius + tmthing->radius;

    if (abs(thing->x - tmx) >= blockdist || abs(thing->y - tmy) >= blockdist) {
        // didn't hit it
        return true;
    }

    // don't clip against self
    if (thing == tmthing)
        return true;

    // MBF: a touchy thing (armed, or alive) goes off when something solid
    // touches it (not pain elementals and their lost souls each other).
    if (thing->flags & MF_TOUCHY && tmthing->flags & MF_SOLID && thing->health > 0 &&
        (thing->intflags & MIF_ARMED || thing->info->seestate) &&
        (thing->type != tmthing->type || thing->type == MT_PLAYER) &&
        thing->z + thing->height >= tmthing->z && tmthing->z + tmthing->height >= thing->z &&
        !(thing->type == MT_PAIN && tmthing->type == MT_SKULL) &&
        !(thing->type == MT_SKULL && tmthing->type == MT_PAIN)) {
        if (!P_Predicting())
            P_DamageMobj(thing, nullptr, nullptr, thing->health);
        return true;
    }

    // check for skulls slamming into things
    if (tmthing->flags & MF_SKULLFLY) {
        damage = ((P_Random() % 8) + 1) * tmthing->info->damage;

        P_DamageMobj(thing, tmthing, tmthing, damage);

        tmthing->flags &= ~MF_SKULLFLY;
        tmthing->momx = tmthing->momy = tmthing->momz = 0;

        P_SetMobjState(tmthing, static_cast<statenum_t>(tmthing->info->spawnstate));

        return false; // stop moving
    }


    // missiles can hit other things (MBF: and bouncing things that are
    // not solid)
    if (tmthing->flags & MF_MISSILE ||
        (tmthing->flags & MF_BOUNCES && !(tmthing->flags & MF_SOLID))) {
        // see if it went over / under
        if (tmthing->z > thing->z + thing->height)
            return true; // overhead
        if (tmthing->z + tmthing->height < thing->z)
            return true; // underneath

        if (tmthing->target && projectileImmune(thing, tmthing->target)) {
            // Don't hit same species as originator.
            if (thing == tmthing->target)
                return true;

            if (thing->type != MT_PLAYER && !DEH_Misc().speciesInfighting) {
                // Explode, but do no damage.
                // Let players missile other players.
                return false;
            }
        }

        if (!(thing->flags & MF_SHOOTABLE)) {
            // didn't do any damage
            return !(thing->flags & MF_SOLID);
        }

        if (tmthing->flags2 & MF2_RIP) {
            // MBF21's ripper: hurts and flies on through.
            damage = ((P_Random() & 3) + 2) * tmthing->info->damage;
            if (!(thing->flags & MF_NOBLOOD))
                P_SpawnBlood(tmthing->x, tmthing->y, tmthing->z, damage, thing);
            if (tmthing->info->ripsound)
                S_StartSound(tmthing, tmthing->info->ripsound);
            P_DamageMobj(thing, tmthing, tmthing->target, damage);
            return true;
        }

        // damage / explode
        damage = ((P_Random() % 8) + 1) * tmthing->info->damage;
        P_DamageMobj(thing, tmthing, tmthing->target, damage);

        // don't traverse any more
        return false;
    }

    // check for special pickup
    if (thing->flags & MF_SPECIAL) {
        solid = thing->flags & MF_SOLID;
        if (tmflags & MF_PICKUP && !P_Predicting()) {
            // can remove thing
            P_TouchSpecialThing(thing, tmthing);
        }
        return !solid;
    }

    return !(thing->flags & MF_SOLID);
}


//
// MOVEMENT CLIPPING
//

//
// P_CheckPosition
// This is purely informative, nothing is modified
// (except things picked up).
//
// in:
//  a mobj_t (can be valid or invalid)
//  a position to be checked
//   (doesn't need to be related to the mobj_t->x,y)
//
// during:
//  special things are touched if MF_PICKUP
//  early out on solid lines?
//
// out:
//  newsubsec
//  floorz
//  ceilingz
//  tmdropoffz
//   the lowest point contacted
//   (monsters won't move to a dropoff)
//  speciallines[]
//  numspeciallines
//
boolean P_CheckPosition(mobj_t* thing, fixed_t x, fixed_t y)
{
    int xl;
    int xh;
    int yl;
    int yh;
    int bx;
    int by;
    subsector_t* newsubsec;

    tmthing = thing;
    tmflags = thing->flags;

    tmx = x;
    tmy = y;

    tmbbox[BOXTOP] = y + tmthing->radius;
    tmbbox[BOXBOTTOM] = y - tmthing->radius;
    tmbbox[BOXRIGHT] = x + tmthing->radius;
    tmbbox[BOXLEFT] = x - tmthing->radius;

    newsubsec = R_PointInSubsector(x, y);
    ceilingline = nullptr;

    // The base floor / ceiling is from the subsector
    // that contains the point.
    // Any contacted lines the step closer together
    // will adjust them.
    tmfloorz = tmdropoffz = newsubsec->sector->floorheight;
    tmceilingz = newsubsec->sector->ceilingheight;

    R_NewValidCount();
    blockline = nullptr;
    numspechit = 0;

    if (tmflags & MF_NOCLIP)
        return true;

    // Check things first, possibly picking things up.
    // The bounding box is extended by MAXRADIUS
    // because mobj_ts are grouped into mapblocks
    // based on their origin point, and can overlap
    // into adjacent blocks by up to MAXRADIUS units.
    xl = (tmbbox[BOXLEFT] - P_Level().bmaporgx - MAXRADIUS) >> MAPBLOCKSHIFT;
    xh = (tmbbox[BOXRIGHT] - P_Level().bmaporgx + MAXRADIUS) >> MAPBLOCKSHIFT;
    yl = (tmbbox[BOXBOTTOM] - P_Level().bmaporgy - MAXRADIUS) >> MAPBLOCKSHIFT;
    yh = (tmbbox[BOXTOP] - P_Level().bmaporgy + MAXRADIUS) >> MAPBLOCKSHIFT;

    for (bx = xl; bx <= xh; bx++)
        for (by = yl; by <= yh; by++)
            if (!P_BlockThingsIterator(bx, by, PIT_CheckThing))
                return false;

    // check lines
    xl = (tmbbox[BOXLEFT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    xh = (tmbbox[BOXRIGHT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    yl = (tmbbox[BOXBOTTOM] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    yh = (tmbbox[BOXTOP] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;

    for (bx = xl; bx <= xh; bx++)
        for (by = yl; by <= yh; by++)
            if (!P_BlockLinesIterator(bx, by, PIT_CheckLine))
                return false;

    return true;
}


//
// P_TryMove
// Attempt to move to a new position,
// crossing special lines unless MF_TELEPORT is set.
//
boolean P_TryMove(mobj_t* thing, fixed_t x, fixed_t y, bool dropoff)
{
    fixed_t oldx;
    fixed_t oldy;
    int side;
    int oldside;
    line_t* ld;

    floatok = false;
    if (!P_CheckPosition(thing, x, y))
        return false; // solid wall or thing

    if (!(thing->flags & MF_NOCLIP)) {
        if (tmceilingz - tmfloorz < thing->height)
            return false; // doesn't fit

        floatok = true;

        if (!(thing->flags & MF_TELEPORT) && tmceilingz - thing->z < thing->height)
            return false; // mobj must lower itself to fit

        if (!(thing->flags & MF_TELEPORT) && tmfloorz - thing->z > 24 * FRACUNIT)
            return false; // too big a step up

        // don't stand over a dropoff (MBF21: unless a scroller or pusher
        // carries it there)
        if (!(thing->flags & (MF_DROPOFF | MF_FLOAT)) && tmfloorz - tmdropoffz > 24 * FRACUNIT &&
            !(dropoff && P_Rules().mbf21 && P_Rules().mbf && (thing->intflags & MIF_SCROLLING)))
            return false;

        // MBF: a thing tipping off a ledge does not climb back.
        if (thing->intflags & MIF_FALLING &&
            tmfloorz - thing->z >
                FixedMul(thing->momx, thing->momx) + FixedMul(thing->momy, thing->momy))
            return false;

        // MBF: a bouncing object does not climb (more than 16).
        if (thing->flags & MF_BOUNCES && !(thing->flags & (MF_MISSILE | MF_NOGRAVITY)) &&
            !(thing->health > 0 && thing->info->seestate) && tmfloorz - thing->z > 16 * FRACUNIT)
            return false;
    }

    // the move is ok,
    // so link the thing into its new position
    P_UnsetThingPosition(thing);

    oldx = thing->x;
    oldy = thing->y;
    thing->floorz = tmfloorz;
    thing->dropoffz = tmdropoffz;
    thing->ceilingz = tmceilingz;
    thing->x = x;
    thing->y = y;

    P_SetThingPosition(thing);

    // if any special lines were hit, do the effect
    if (!(thing->flags & (MF_TELEPORT | MF_NOCLIP))) {
        while (numspechit--) {
            // see if the line was crossed
            ld = spechit[numspechit];
            side = P_PointOnLineSide(thing->x, thing->y, ld);
            oldside = P_PointOnLineSide(oldx, oldy, ld);
            if (side != oldside) {
                if (ld->special && !P_Predicting())
                    P_CrossSpecialLine(ld - P_Level().lines, oldside, thing);
            }
        }
    }

    return true;
}


//
// MBF's torque: a lifeless thing hanging over a ledge tips off it, faster
// the longer it hangs (its gear).
//
static mobj_t* g_torqueThing;
static fixed_t g_torqueBox[4];

static boolean PIT_ApplyTorque(line_t* ld)
{
    if (!ld->backsector || !(ld->dx || ld->dy) || g_torqueBox[BOXRIGHT] <= ld->bbox[BOXLEFT] ||
        g_torqueBox[BOXLEFT] >= ld->bbox[BOXRIGHT] || g_torqueBox[BOXTOP] <= ld->bbox[BOXBOTTOM] ||
        g_torqueBox[BOXBOTTOM] >= ld->bbox[BOXTOP] || P_BoxOnLineSide(g_torqueBox, ld) != -1)
        return true;
    mobj_t* mo = g_torqueThing;
    // Which side of the line the centre is on, scaled by its length.
    fixed_t dist = +(ld->dx >> FRACBITS) * (mo->y >> FRACBITS) -
                   (ld->dy >> FRACBITS) * (mo->x >> FRACBITS) -
                   (ld->dx >> FRACBITS) * (ld->v1->y >> FRACBITS) +
                   (ld->dy >> FRACBITS) * (ld->v1->x >> FRACBITS);
    // Over the lower side's floor, with the higher side under it.
    if (dist < 0 ? ld->frontsector->floorheight < mo->z && ld->backsector->floorheight >= mo->z
                 : ld->backsector->floorheight < mo->z && ld->frontsector->floorheight >= mo->z) {
        fixed_t x = std::abs(ld->dx);
        fixed_t y = std::abs(ld->dy);
        if (y > x)
            std::swap(x, y);
        y = finesine[(tantoangle[FixedDiv(y, x) >> DBITS] + ANG90) >> ANGLETOFINESHIFT];
        dist = FixedDiv(FixedMul(dist, mo->gear < OVERDRIVE ? y << -(mo->gear - OVERDRIVE)
                                                            : y >> +(mo->gear - OVERDRIVE)),
                        x);
        x = FixedMul(ld->dy, dist);
        y = FixedMul(ld->dx, dist);
        dist = FixedMul(x, x) + FixedMul(y, y);
        while (dist > FRACUNIT * 4 && mo->gear < MAXGEAR) {
            ++mo->gear;
            x >>= 1;
            y >>= 1;
            dist >>= 1;
        }
        mo->momx -= x;
        mo->momy += y;
    }
    return true;
}

void P_ApplyTorque(mobj_t* mo)
{
    g_torqueBox[BOXLEFT] = mo->x - mo->radius;
    g_torqueBox[BOXRIGHT] = mo->x + mo->radius;
    g_torqueBox[BOXBOTTOM] = mo->y - mo->radius;
    g_torqueBox[BOXTOP] = mo->y + mo->radius;
    const int xl = (g_torqueBox[BOXLEFT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    const int xh = (g_torqueBox[BOXRIGHT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    const int yl = (g_torqueBox[BOXBOTTOM] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    const int yh = (g_torqueBox[BOXTOP] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    const int flags = mo->intflags;
    g_torqueThing = mo;
    R_NewValidCount();
    for (int bx = xl; bx <= xh; bx++)
        for (int by = yl; by <= yh; by++)
            P_BlockLinesIterator(bx, by, PIT_ApplyTorque);
    if (mo->momx | mo->momy)
        mo->intflags |= MIF_FALLING;
    else
        mo->intflags &= ~MIF_FALLING;
    if (!((mo->intflags | flags) & MIF_FALLING))
        mo->gear = 0; // not falling for a while
    else if (mo->gear < MAXGEAR)
        mo->gear++;
}


//
// P_ThingHeightClip
// Takes a valid thing and adjusts the thing->floorz,
// thing->ceilingz, and possibly thing->z.
// This is called for all nearby monsters
// whenever a sector changes height.
// If the thing doesn't fit,
// the z will be set to the lowest value
// and false will be returned.
//
static boolean P_ThingHeightClip(mobj_t* thing)
{
    boolean onfloor;

    onfloor = (thing->z == thing->floorz);

    P_CheckPosition(thing, thing->x, thing->y);
    // what about stranding a monster partially off an edge?

    thing->floorz = tmfloorz;
    thing->dropoffz = tmdropoffz;
    thing->ceilingz = tmceilingz;

    if (onfloor) {
        // walking monsters rise and fall with the floor
        thing->z = thing->floorz;
    } else {
        // don't adjust a floating monster unless forced to
        if (thing->z + thing->height > thing->ceilingz)
            thing->z = thing->ceilingz - thing->height;
    }

    if (thing->ceilingz - thing->floorz < thing->height)
        return false;

    return true;
}


//
// SLIDE MOVE
// Allows the player to slide along any angled walls.
//
static fixed_t bestslidefrac;
static fixed_t secondslidefrac;

static line_t* bestslideline;
static line_t* secondslideline;

static mobj_t* slidemo;

static fixed_t tmxmove;
static fixed_t tmymove;


//
// P_HitSlideLine
// Adjusts the xmove / ymove
// so that the next move will slide along the wall.
//
static void P_HitSlideLine(line_t* ld)
{
    int side;

    angle_t lineangle;
    angle_t moveangle;
    angle_t deltaangle;

    fixed_t movelen;
    fixed_t newlen;


    if (ld->slopetype == ST_HORIZONTAL) {
        tmymove = 0;
        return;
    }

    if (ld->slopetype == ST_VERTICAL) {
        tmxmove = 0;
        return;
    }

    side = P_PointOnLineSide(slidemo->x, slidemo->y, ld);

    lineangle = R_PointToAngle2(0, 0, ld->dx, ld->dy);

    if (side == 1)
        lineangle += ANG180;

    moveangle = R_PointToAngle2(0, 0, tmxmove, tmymove);
    deltaangle = moveangle - lineangle;

    if (deltaangle > ANG180)
        deltaangle += ANG180;
    //	I_Error ("SlideLine: ang>ANG180");

    lineangle >>= ANGLETOFINESHIFT;
    deltaangle >>= ANGLETOFINESHIFT;

    movelen = P_AproxDistance(tmxmove, tmymove);
    newlen = FixedMul(movelen, finecosine[deltaangle]);

    tmxmove = FixedMul(newlen, finecosine[lineangle]);
    tmymove = FixedMul(newlen, finesine[lineangle]);
}


//
// PTR_SlideTraverse
//
static boolean PTR_SlideTraverse(intercept_t* in)
{
    line_t* li;

    if (!in->isaline)
        I_Error("PTR_SlideTraverse: not a line?");

    li = in->d.line;

    if (!(li->flags & ML_TWOSIDED)) {
        if (P_PointOnLineSide(slidemo->x, slidemo->y, li)) {
            // don't hit the back side
            return true;
        }
        goto isblocking;
    }

    // set openrange, opentop, openbottom
    P_LineOpening(li);

    if (openrange < slidemo->height)
        goto isblocking; // doesn't fit

    if (opentop - slidemo->z < slidemo->height)
        goto isblocking; // mobj is too high

    if (openbottom - slidemo->z > 24 * FRACUNIT)
        goto isblocking; // too big a step up

    // this line doesn't block movement
    return true;

    // the line does block movement,
    // see if it is closer than best so far
isblocking:
    if (in->frac < bestslidefrac) {
        secondslidefrac = bestslidefrac;
        secondslideline = bestslideline;
        bestslidefrac = in->frac;
        bestslideline = li;
    }

    return false; // stop
}


//
// P_SlideMove
// The momx / momy move is bad, so try to slide
// along a wall.
// Find the first line hit, move flush to it,
// and slide along it
//
// This is a kludgy mess.
//
void P_SlideMove(mobj_t* mo)
{
    fixed_t leadx;
    fixed_t leady;
    fixed_t trailx;
    fixed_t traily;
    fixed_t newx;
    fixed_t newy;
    int hitcount;

    slidemo = mo;
    hitcount = 0;

retry:
    if (++hitcount == 3)
        goto stairstep; // don't loop forever


    // trace along the three leading corners
    if (mo->momx > 0) {
        leadx = mo->x + mo->radius;
        trailx = mo->x - mo->radius;
    } else {
        leadx = mo->x - mo->radius;
        trailx = mo->x + mo->radius;
    }

    if (mo->momy > 0) {
        leady = mo->y + mo->radius;
        traily = mo->y - mo->radius;
    } else {
        leady = mo->y - mo->radius;
        traily = mo->y + mo->radius;
    }

    bestslidefrac = FRACUNIT + 1;

    P_PathTraverse(leadx, leady, leadx + mo->momx, leady + mo->momy, PT_ADDLINES,
                   PTR_SlideTraverse);
    P_PathTraverse(trailx, leady, trailx + mo->momx, leady + mo->momy, PT_ADDLINES,
                   PTR_SlideTraverse);
    P_PathTraverse(leadx, traily, leadx + mo->momx, traily + mo->momy, PT_ADDLINES,
                   PTR_SlideTraverse);

    // move up to the wall
    if (bestslidefrac == FRACUNIT + 1) {
        // the move most have hit the middle, so stairstep
    stairstep:
        if (!P_TryMove(mo, mo->x, mo->y + mo->momy))
            P_TryMove(mo, mo->x + mo->momx, mo->y);
        return;
    }

    // fudge a bit to make sure it doesn't hit
    bestslidefrac -= 0x800;
    if (bestslidefrac > 0) {
        newx = FixedMul(mo->momx, bestslidefrac);
        newy = FixedMul(mo->momy, bestslidefrac);

        if (!P_TryMove(mo, mo->x + newx, mo->y + newy))
            goto stairstep;
    }

    // Now continue along the wall.
    // First calculate remainder.
    bestslidefrac = FRACUNIT - (bestslidefrac + 0x800);

    if (bestslidefrac > FRACUNIT)
        bestslidefrac = FRACUNIT;

    if (bestslidefrac <= 0)
        return;

    tmxmove = FixedMul(mo->momx, bestslidefrac);
    tmymove = FixedMul(mo->momy, bestslidefrac);

    P_HitSlideLine(bestslideline); // clip the moves

    mo->momx = tmxmove;
    mo->momy = tmymove;

    if (!P_TryMove(mo, mo->x + tmxmove, mo->y + tmymove)) {
        goto retry;
    }
}


//
// P_LineAttack
//
mobj_t* linetarget; // who got hit (or nullptr)
static mobj_t* shootthing;

// Height if not aiming up or down
// ???: use slope for monsters?
static fixed_t shootz;

static int la_damage;
fixed_t attackrange;

static fixed_t aimslope;

// slopes to top and bottom of target


//
// PTR_AimTraverse
// Sets linetaget and aimslope when a target is aimed at.
//
// Things P_AimLineAttack looks past (MBF's player aim: friends first).
static int g_aimSkip = 0;

static boolean PTR_AimTraverse(intercept_t* in)
{
    line_t* li;
    mobj_t* th;
    fixed_t slope;
    fixed_t thingtopslope;
    fixed_t thingbottomslope;
    fixed_t dist;

    if (in->isaline) {
        li = in->d.line;

        if (!(li->flags & ML_TWOSIDED))
            return false; // stop

        // Crosses a two sided line.
        // A two sided line will restrict
        // the possible target ranges.
        P_LineOpening(li);

        if (openbottom >= opentop)
            return false; // stop

        dist = FixedMul(attackrange, in->frac);

        if (li->frontsector->floorheight != li->backsector->floorheight) {
            slope = FixedDiv(openbottom - shootz, dist);
            if (slope > bottomslope)
                bottomslope = slope;
        }

        if (li->frontsector->ceilingheight != li->backsector->ceilingheight) {
            slope = FixedDiv(opentop - shootz, dist);
            if (slope < topslope)
                topslope = slope;
        }

        if (topslope <= bottomslope)
            return false; // stop

        return true; // shot continues
    }

    // shoot a thing
    th = in->d.thing;
    if (th->flags & g_aimSkip)
        return true; // (MBF: friends, on the first try)
    if (th == shootthing)
        return true; // can't shoot self

    if (!(th->flags & MF_SHOOTABLE))
        return true; // corpse or something

    // check angles to see if the thing can be aimed at
    dist = FixedMul(attackrange, in->frac);
    thingtopslope = FixedDiv(th->z + th->height - shootz, dist);

    if (thingtopslope < bottomslope)
        return true; // shot over the thing

    thingbottomslope = FixedDiv(th->z - shootz, dist);

    if (thingbottomslope > topslope)
        return true; // shot under the thing

    // this thing can be hit!
    if (thingtopslope > topslope)
        thingtopslope = topslope;

    if (thingbottomslope < bottomslope)
        thingbottomslope = bottomslope;

    aimslope = (thingtopslope + thingbottomslope) / 2;
    linetarget = th;

    return false; // don't go any farther
}


//
// PTR_ShootTraverse
//
static boolean PTR_ShootTraverse(intercept_t* in)
{
    fixed_t x;
    fixed_t y;
    fixed_t z;
    fixed_t frac;

    line_t* li;

    mobj_t* th;

    fixed_t slope;
    fixed_t dist;
    fixed_t thingtopslope;
    fixed_t thingbottomslope;

    if (in->isaline) {
        li = in->d.line;

        if (li->special)
            P_ShootSpecialLine(shootthing, li);

        if (!(li->flags & ML_TWOSIDED))
            goto hitline;

        // crosses a two sided line
        P_LineOpening(li);

        dist = FixedMul(attackrange, in->frac);

        if (li->frontsector->floorheight != li->backsector->floorheight) {
            slope = FixedDiv(openbottom - shootz, dist);
            if (slope > aimslope)
                goto hitline;
        }

        if (li->frontsector->ceilingheight != li->backsector->ceilingheight) {
            slope = FixedDiv(opentop - shootz, dist);
            if (slope < aimslope)
                goto hitline;
        }

        // shot continues
        return true;


        // hit line
    hitline:
        // position a bit closer
        frac = in->frac - FixedDiv(4 * FRACUNIT, attackrange);
        x = trace.x + FixedMul(trace.dx, frac);
        y = trace.y + FixedMul(trace.dy, frac);
        z = shootz + FixedMul(aimslope, FixedMul(frac, attackrange));

        if (li->frontsector->ceilingpic == R_Data().skyflatnum) {
            // don't shoot the sky!
            if (z > li->frontsector->ceilingheight)
                return false;

            // it's a sky hack wall
            if (li->backsector && li->backsector->ceilingpic == R_Data().skyflatnum)
                return false;
        }

        // Spawn bullet puffs.
        P_SpawnPuff(x, y, z);

        // don't go any farther
        return false;
    }

    // shoot a thing
    th = in->d.thing;
    if (th == shootthing)
        return true; // can't shoot self

    if (!(th->flags & MF_SHOOTABLE))
        return true; // corpse or something

    // check angles to see if the thing can be aimed at
    dist = FixedMul(attackrange, in->frac);
    thingtopslope = FixedDiv(th->z + th->height - shootz, dist);

    if (thingtopslope < aimslope)
        return true; // shot over the thing

    thingbottomslope = FixedDiv(th->z - shootz, dist);

    if (thingbottomslope > aimslope)
        return true; // shot under the thing


    // hit thing
    // position a bit closer
    frac = in->frac - FixedDiv(10 * FRACUNIT, attackrange);

    x = trace.x + FixedMul(trace.dx, frac);
    y = trace.y + FixedMul(trace.dy, frac);
    z = shootz + FixedMul(aimslope, FixedMul(frac, attackrange));

    // Spawn bullet puffs or blod spots,
    // depending on target type.
    if (in->d.thing->flags & MF_NOBLOOD)
        P_SpawnPuff(x, y, z);
    else
        P_SpawnBlood(x, y, z, la_damage, in->d.thing);

    if (la_damage)
        P_DamageMobj(th, shootthing, shootthing, la_damage);

    // don't go any farther
    return false;
}


//
// P_AimLineAttack
//
fixed_t P_AimLineAttack(mobj_t* t1, angle_t angle, fixed_t distance, int skipFlags)
{
    fixed_t x2;
    fixed_t y2;

    g_aimSkip = skipFlags;
    t1 = P_SubstNullMobj(t1);

    angle >>= ANGLETOFINESHIFT;
    shootthing = t1;

    x2 = t1->x + (distance >> FRACBITS) * finecosine[angle];
    y2 = t1->y + (distance >> FRACBITS) * finesine[angle];
    shootz = t1->z + (t1->height >> 1) + 8 * FRACUNIT;

    // can't shoot outside view angles
    topslope = 100 * FRACUNIT / 160;
    bottomslope = -100 * FRACUNIT / 160;

    attackrange = distance;
    linetarget = nullptr;

    P_PathTraverse(t1->x, t1->y, x2, y2, PT_ADDLINES | PT_ADDTHINGS, PTR_AimTraverse);

    g_aimSkip = 0;
    if (linetarget)
        return aimslope;

    return 0;
}


//
// P_LineAttack
// If damage == 0, it is just a test trace
// that will leave linetarget set.
//
void P_LineAttack(mobj_t* t1, angle_t angle, fixed_t distance, fixed_t slope, int damage)
{
    fixed_t x2;
    fixed_t y2;

    angle >>= ANGLETOFINESHIFT;
    shootthing = t1;
    la_damage = damage;
    x2 = t1->x + (distance >> FRACBITS) * finecosine[angle];
    y2 = t1->y + (distance >> FRACBITS) * finesine[angle];
    shootz = t1->z + (t1->height >> 1) + 8 * FRACUNIT;
    attackrange = distance;
    aimslope = slope;

    P_PathTraverse(t1->x, t1->y, x2, y2, PT_ADDLINES | PT_ADDTHINGS, PTR_ShootTraverse);
}


//
// USE LINES
//
static mobj_t* usething;

static boolean PTR_UseTraverse(intercept_t* in)
{
    int side;

    if (!in->d.line->special) {
        P_LineOpening(in->d.line);
        if (openrange <= 0) {
            S_StartSound(usething, sfx_noway);

            // can't use through a wall
            return false;
        }
        // not a special line, but keep checking
        return true;
    }

    side = 0;
    if (P_PointOnLineSide(usething->x, usething->y, in->d.line) == 1)
        side = 1;

    //	return false;		// don't use back side

    P_UseSpecialLine(usething, in->d.line, side);

    // can't use for than one special line in a row (Boom: unless the line
    // passes use on)
    return P_Rules().boom && (in->d.line->flags & ML_PASSUSE);
}


//
// P_UseLines
// Looks for special lines in front of the player to activate.
//
void P_UseLines(player_t* player)
{
    int angle;
    fixed_t x1;
    fixed_t y1;
    fixed_t x2;
    fixed_t y2;

    usething = player->mo;

    angle = player->mo->angle >> ANGLETOFINESHIFT;

    x1 = player->mo->x;
    y1 = player->mo->y;
    x2 = x1 + (USERANGE >> FRACBITS) * finecosine[angle];
    y2 = y1 + (USERANGE >> FRACBITS) * finesine[angle];

    P_PathTraverse(x1, y1, x2, y2, PT_ADDLINES, PTR_UseTraverse);
}


//
// RADIUS ATTACK
//
static mobj_t* bombsource;
static mobj_t* bombspot;
static int bombdamage;
static int bombdistance; // MBF21: its reach (the damage, in the original games')


//
// PIT_RadiusAttack
// "bombsource" is the creature
// that caused the explosion at "bombspot".
//
static boolean PIT_RadiusAttack(mobj_t* thing)
{
    fixed_t dx;
    fixed_t dy;
    fixed_t dist;

    if (!(thing->flags & (MF_SHOOTABLE | MF_BOUNCES)))
        return true;

    // MBF21: the same splash group (none by default).
    const int splash = mobjinfo[thing->type].splash_group;
    if (splash != SG_DEFAULT && splash == mobjinfo[bombspot->type].splash_group)
        return true;

    // Boss spider and cyborg
    // take no damage from concussion (MBF21: by its flags).
    if ((thing->flags2 & (MF2_NORADIUSDMG | MF2_BOSS)) && !(bombspot->flags2 & MF2_FORCERADIUSDMG))
        return true;

    dx = abs(thing->x - bombspot->x);
    dy = abs(thing->y - bombspot->y);

    dist = dx > dy ? dx : dy;
    dist = (dist - thing->radius) >> FRACBITS;

    if (dist < 0)
        dist = 0;

    if (dist >= bombdistance)
        return true; // out of range

    if (P_CheckSight(thing, bombspot)) {
        // must be in direct path (MBF21: damage falls off over the reach)
        const int damage = bombdistance == bombdamage
                               ? bombdamage - dist
                               : bombdamage * (bombdistance - dist) / bombdistance + 1;
        P_DamageMobj(thing, bombspot, bombsource, damage);
    }

    return true;
}


//
// P_RadiusAttack
// Source is the creature that caused the explosion at spot.
//
void P_RadiusAttack(mobj_t* spot, mobj_t* source, int damage)
{
    P_RadiusAttackFull(spot, source, damage, damage);
}

void P_RadiusAttackFull(mobj_t* spot, mobj_t* source, int damage, int distance)
{
    int x;
    int y;

    int xl;
    int xh;
    int yl;
    int yh;

    fixed_t dist;

    dist = (distance + MAXRADIUS) << FRACBITS;
    yh = (spot->y + dist - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    yl = (spot->y - dist - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    xh = (spot->x + dist - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    xl = (spot->x - dist - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    bombspot = spot;
    bombsource = source;
    bombdamage = damage;
    bombdistance = distance;

    for (y = yl; y <= yh; y++)
        for (x = xl; x <= xh; x++)
            P_BlockThingsIterator(x, y, PIT_RadiusAttack);
}


//
// SECTOR HEIGHT CHANGING
// After modifying a sectors floor or ceiling height,
// call this routine to adjust the positions
// of all things that touch the sector.
//
// If anything doesn't fit anymore, true will be returned.
// If crunch is true, they will take damage
//  as they are being crushed.
// If Crunch is false, you should set the sector height back
//  the way it was and call P_ChangeSector again
//  to undo the changes.
//
static boolean crushchange;
static boolean nofit;


//
// PIT_ChangeSector
//
static boolean PIT_ChangeSector(mobj_t* thing)
{
    mobj_t* mo;

    if (P_ThingHeightClip(thing)) {
        // keep checking
        return true;
    }


    // crunch bodies to giblets
    if (thing->health <= 0) {
        P_SetMobjState(thing, S_GIBS);

        thing->flags &= ~MF_SOLID;
        thing->height = 0;
        thing->radius = 0;

        // keep checking
        return true;
    }

    // crunch dropped items
    if (thing->flags & MF_DROPPED) {
        P_RemoveMobj(thing);

        // keep checking
        return true;
    }

    // MBF: a crushed touchy thing goes off.
    if (thing->flags & MF_TOUCHY &&
        (thing->intflags & MIF_ARMED || (thing->health > 0 && thing->info->seestate))) {
        P_DamageMobj(thing, nullptr, nullptr, thing->health);
        return true;
    }

    if (!(thing->flags & MF_SHOOTABLE)) {
        // assume it is bloody gibs or something
        return true;
    }

    nofit = true;

    if (crushchange && !(P_LevelState().leveltime & 3)) {
        P_DamageMobj(thing, nullptr, nullptr, 10);

        // spray blood in a random direction
        mo = P_SpawnMobj(thing->x, thing->y, thing->z + thing->height / 2, MT_BLOOD);
        mo->bloodcolor = thing->info->bloodcolor;

        mo->momx = (P_Random() - P_Random()) << 12;
        mo->momy = (P_Random() - P_Random()) << 12;
    }

    // keep checking (crush other things)
    return true;
}


//
// P_ChangeSector
//
boolean P_ChangeSector(sector_t* sector, boolean crunch)
{
    int x;
    int y;

    nofit = false;
    crushchange = crunch;

    // re-check heights for all things near the moving sector
    for (x = sector->blockbox[BOXLEFT]; x <= sector->blockbox[BOXRIGHT]; x++)
        for (y = sector->blockbox[BOXBOTTOM]; y <= sector->blockbox[BOXTOP]; y++)
            P_BlockThingsIterator(x, y, PIT_ChangeSector);


    return nofit;
}

// PREDICTION (play/p_predict): what the move code leaves in this file's
// globals for the next tic (vanilla reads some of it stale), kept before a
// prediction and put back after it.
namespace {
std::vector<unsigned char> g_keptMoveState;
std::vector<line_t*> g_keptSpechit;
#define P_MAP_MOVE_STATE(X)                                                                        \
    X(tmbbox)                                                                                      \
    X(tmthing)                                                                                     \
    X(tmflags) X(tmx) X(tmy) X(floatok) X(tmfloorz) X(tmceilingz) X(tmdropoffz) X(ceilingline)     \
        X(numspechit) X(blockline) X(g_torqueThing) X(g_torqueBox) X(bestslidefrac)                \
            X(secondslidefrac) X(bestslideline) X(secondslideline) X(slidemo) X(tmxmove)           \
                X(tmymove) X(linetarget) X(shootthing) X(shootz) X(la_damage) X(attackrange)       \
                    X(aimslope) X(g_aimSkip) X(usething) X(bombsource) X(bombspot) X(bombdamage)   \
                        X(bombdistance) X(crushchange) X(nofit)
} // namespace

void P_MapKeepMoveState()
{
    g_keptMoveState.clear();
    const auto keep = [](const auto& value) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
        g_keptMoveState.insert(g_keptMoveState.end(), bytes, bytes + sizeof(value));
    };
#define P_KEEP(v) keep(v);
    P_MAP_MOVE_STATE(P_KEEP)
#undef P_KEEP
    g_keptSpechit = spechit;
}

void P_MapRestoreMoveState()
{
    std::size_t at = 0;
    const auto restore = [&at](auto& value) {
        std::memcpy(&value, g_keptMoveState.data() + at, sizeof(value));
        at += sizeof(value);
    };
#define P_RESTORE(v) restore(v);
    P_MAP_MOVE_STATE(P_RESTORE)
#undef P_RESTORE
    spechit = g_keptSpechit;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(secondslidefrac, secondslideline, linetarget, numspechit, attackrange, ceilingline,
         floatok, tmfloorz, blockline, bombdamage, bombsource, shootthing, tmceilingz, tmdropoffz,
         crushchange, g_torqueBox, bombdistance, bestslidefrac, bestslideline, g_torqueThing, tmx,
         tmy, nofit, shootz, tmbbox, slidemo, tmflags, tmthing, tmxmove, tmymove, aimslope,
         bombspot, usething, g_aimSkip, la_damage);
PER_GAME_REMADE([] { std::vector<line_t*>(MAXSPECIALCROSS).swap(spechit); });
PER_GAME_REMADE([] {
    std::vector<unsigned char>().swap(g_keptMoveState);
    std::vector<line_t*>().swap(g_keptSpechit);
});

} // namespace engine
