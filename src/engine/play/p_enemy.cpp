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
//	Enemy thinking, AI.
//	Action Pointer Functions
//	that are associated with states/frames.
//
//-----------------------------------------------------------------------------

#include <cstdlib>

#include "game/g_mapinfo.h"
#include "core/per_game.h"

#include <algorithm>
#include <vector>
#include "core/m_bbox.h"
#include "core/m_random.h"
#include "sys/i_system.h"

#include "core/doomdef.h"
#include "play/p_local.h"
#include "play/p_mbf.h"
#include "play/p_scroll.h"

#include "sound/s_sound.h"

#include "game/g_game.h"

// State.
#include "core/doomstat.h"
#include "render/r_state.h"

// Data.
#include "core/sounds.h"
#include "game/d_options.h"
#include "game/g_session.h"
#include "play/p_rules.h"

namespace engine {


enum dirtype_t
{
    DI_EAST,
    DI_NORTHEAST,
    DI_NORTH,
    DI_NORTHWEST,
    DI_WEST,
    DI_SOUTHWEST,
    DI_SOUTH,
    DI_SOUTHEAST,
    DI_NODIR,
    NUMDIRS
};


//
// P_NewChaseDir related LUT.
//
static dirtype_t opposite[] = {DI_WEST,      DI_SOUTHWEST, DI_SOUTH,     DI_SOUTHEAST, DI_EAST,
                               DI_NORTHEAST, DI_NORTH,     DI_NORTHWEST, DI_NODIR};

static dirtype_t diags[] = {DI_NORTHWEST, DI_NORTHEAST, DI_SOUTHWEST, DI_SOUTHEAST};


void A_FaceTarget(mobj_t* actor);
void A_Fall(mobj_t* actor);


//
// ENEMY THINKING
// Enemies are allways spawned
// with targetplayer = -1, threshold = 0
// Most monsters are spawned unaware of all players,
// but some can be made preaware
//


//
// Called by P_NoiseAlert.
// Recursively traverse adjacent sectors,
// sound blocking lines cut off traversal.
//

static mobj_t* soundtarget;

static void P_RecursiveSound(sector_t* sec, int soundblocks)
{
    int i;
    line_t* check;
    sector_t* other;

    // wake up all monsters in this sector
    if (sec->validcount == R_ValidCount() && sec->soundtraversed <= soundblocks + 1) {
        return; // already flooded
    }

    sec->validcount = R_ValidCount();
    sec->soundtraversed = soundblocks + 1;
    sec->soundtarget = soundtarget;

    for (i = 0; i < sec->linecount; i++) {
        check = sec->lines[i];
        if (!(check->flags & ML_TWOSIDED))
            continue;

        P_LineOpening(check);

        if (openrange <= 0)
            continue; // closed door

        if (P_Level().sides[check->sidenum[0]].sector == sec)
            other = P_Level().sides[check->sidenum[1]].sector;
        else
            other = P_Level().sides[check->sidenum[0]].sector;

        if (check->flags & ML_SOUNDBLOCK) {
            if (!soundblocks)
                P_RecursiveSound(other, 1);
        } else
            P_RecursiveSound(other, soundblocks);
    }
}


//
// P_NoiseAlert
// If a monster yells at a player,
// it will alert other monsters to the player.
//
void P_NoiseAlert(mobj_t* target, mobj_t* emmiter)
{
    soundtarget = target;
    R_NewValidCount();
    P_RecursiveSound(emmiter->subsector->sector, 0);
}


//
// P_CheckMeleeRange
//
bool P_CheckMeleeRange(mobj_t* actor)
{
    mobj_t* pl;
    fixed_t dist;

    if (!actor->target)
        return false;

    pl = actor->target;
    if (actor->flags & pl->flags & MF_FRIEND)
        return false; // (MBF: friends do not hit each other)
    dist = P_AproxDistance(pl->x - actor->x, pl->y - actor->y);

    // (MBF21: the thing's melee range, MELEERANGE for the original ones.)
    if (dist >= actor->info->meleerange - 20 * FRACUNIT + pl->info->radius)
        return false;

    if (!P_CheckSight(actor, actor->target))
        return false;

    return true;
}

//
// MBF's friends (Rules::mbf)
//

// A friend whose shot at its target would hit another friend first.
static bool hitFriend(mobj_t* actor)
{
    if (!(actor->flags & MF_FRIEND) || !actor->target)
        return false;
    P_AimLineAttack(actor, R_PointToAngle2(actor->x, actor->y, actor->target->x, actor->target->y),
                    P_AproxDistance(actor->x - actor->target->x, actor->y - actor->target->y));
    return linetarget && linetarget != actor->target &&
           !((linetarget->flags ^ actor->flags) & MF_FRIEND);
}

// Whether a thing stands on a lift (its friends then follow closely).
static bool onLift(const mobj_t* actor)
{
    sector_t* sec = actor->subsector->sector;
    if (P_FloorData(sec) && static_cast<thinker_t*>(P_FloorData(sec))->kind == ThinkerKind::Plat)
        return true;
    if (!sec->tag)
        return false;
    for (const line_t& l : P_Level().lines) {
        if (l.tag != sec->tag)
            continue;
        switch (l.special) {
        case 10:
        case 14:
        case 15:
        case 20:
        case 21:
        case 22:
        case 47:
        case 53:
        case 62:
        case 66:
        case 67:
        case 68:
        case 87:
        case 88:
        case 95:
        case 120:
        case 121:
        case 122:
        case 123:
        case 143:
        case 162:
        case 163:
        case 181:
        case 182:
        case 144:
        case 148:
        case 149:
        case 211:
        case 227:
        case 228:
        case 231:
        case 232:
        case 235:
        case 236:
            return true;
        default:
            break;
        }
    }
    return false;
}

static bool isVisible(mobj_t* actor, mobj_t* mo, bool allaround)
{
    if (!allaround) {
        const angle_t an = R_PointToAngle2(actor->x, actor->y, mo->x, mo->y) - actor->angle;
        if (an > ANG90 && an < ANG270 &&
            P_AproxDistance(mo->x - actor->x, mo->y - actor->y) > MELEERANGE)
            return false;
    }
    return P_CheckSight(actor, mo);
}

static mobj_t* g_seeker;
static bool g_seekAllAround;

// PIT: a monster on the other side, in view, becomes g_seeker's target
// (false stops the search).
static boolean PIT_FindTarget(mobj_t* mo)
{
    mobj_t* actor = g_seeker;
    if (!((mo->flags ^ actor->flags) & MF_FRIEND && mo->health > 0 &&
          (mo->flags & MF_COUNTKILL || mo->type == MT_SKULL)))
        return true;
    // One already fighting one of ours, and healthy, is left to it.
    if (const mobj_t* targ = mo->target; targ && targ->target == mo && P_Random() > 100 &&
                                         (targ->flags ^ mo->flags) & MF_FRIEND &&
                                         targ->health * 2 >= targ->info->spawnhealth)
        return true;
    if (!isVisible(actor, mo, g_seekAllAround))
        return true;
    actor->lastenemy = actor->target;
    actor->target = mo;
    return false;
}

// A monster of the other side for `actor` to fight (its last enemy first):
// in the blocks around it, then any.
static bool lookForMonsters(mobj_t* actor, bool allaround)
{
    if (P_Rules().options.monstersRemember && actor->lastenemy && actor->lastenemy->health > 0 &&
        !(actor->lastenemy->flags & actor->flags & MF_FRIEND)) {
        actor->target = actor->lastenemy;
        actor->lastenemy = nullptr;
        return true;
    }

    // The other side's monsters (not players: those are looked for apart),
    // in the things' order. Both sides' lists are made in one pass and kept
    // until the things change (or the next tic): a monster that sees no
    // player looks here, and going through every thing each time was most
    // of a big map's tic on a PSP (Legacy of Rust's MAP12: 343 monsters,
    // 1,250 things).
    static std::vector<mobj_t*> sides[2]; // [0] not friends, [1] friends
    static unsigned madeFor = 0;
    static int madeAt = -1;
    PER_GAME(sides, madeFor, madeAt);
    if (madeFor != P_ThingsGeneration() || madeAt != P_LevelState().leveltime) {
        sides[0].clear();
        sides[1].clear();
        for (mobj_t* mo : P_Mobjs())
            if (!mo->player && (mo->flags & MF_COUNTKILL || mo->type == MT_SKULL))
                sides[(mo->flags & MF_FRIEND) ? 1 : 0].push_back(mo);
        madeFor = P_ThingsGeneration();
        madeAt = P_LevelState().leveltime;
    }
    const std::vector<mobj_t*>& others = sides[(actor->flags & MF_FRIEND) ? 0 : 1];
    if (others.empty())
        return false;

    g_seeker = actor;
    g_seekAllAround = allaround;
    const int x = (actor->x - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    const int y = (actor->y - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    if (!P_BlockThingsIterator(x, y, PIT_FindTarget))
        return true;
    for (int d = 1; d < 5; d++) {
        for (int i = -d; i < d; i++)
            if (!P_BlockThingsIterator(x + i, y - d, PIT_FindTarget) ||
                !P_BlockThingsIterator(x + i + 1, y + d, PIT_FindTarget) ||
                !P_BlockThingsIterator(x - d, y + i + 1, PIT_FindTarget) ||
                !P_BlockThingsIterator(x + d, y + i, PIT_FindTarget))
                return true;
    }
    int n = (P_Random() & 31) + 15;
    for (mobj_t* mo : others) {
        if (--n < 0)
            break;
        if (!PIT_FindTarget(mo))
            return true;
    }
    return false;
}

// A friend's player to follow: one in view, else any alive.
static bool lookForLeader(mobj_t* actor, bool allaround)
{
    for (int anyone = 0; anyone <= 1; anyone++)
        for (int c = 0; c < MAXPLAYERS; c++)
            if (G_Session().playeringame[c] && players[c].playerstate == PST_LIVE &&
                players[c].mo && (anyone || isVisible(actor, players[c].mo, allaround != 0))) {
                actor->target = players[c].mo;
                if (actor->info->missilestate) {
                    P_SetMobjState(actor, static_cast<statenum_t>(actor->info->seestate));
                    actor->flags &= ~MF_JUSTHIT;
                }
                return true;
            }
    return false;
}

static boolean P_LookForPlayers(mobj_t* actor, boolean allaround);

// MBF's help_friends: a healthy monster joins a hurt ally's fight.
static bool helpFriend(mobj_t* actor)
{
    if (actor->health * 3 < actor->info->spawnhealth)
        return false;
    g_seeker = actor;
    g_seekAllAround = true;
    for (mobj_t* mo : P_Mobjs()) {
        if (mo == actor || (mo->flags ^ actor->flags) & MF_FRIEND || !(mo->flags & MF_COUNTKILL) ||
            mo->health <= 0)
            continue;
        if (mo->health * 2 >= mo->info->spawnhealth) {
            if (P_Random() < 180)
                break;
        } else if (mo->flags & MF_JUSTHIT && mo->target && mo->target != actor->target &&
                   !PIT_FindTarget(mo->target)) {
            actor->threshold = BASETHRESHOLD;
            return true;
        }
    }
    return false;
}

// MBF: friends look for enemies, then their player; enemies for players,
// then friends.
static bool lookForTargets(mobj_t* actor, bool allaround)
{
    if (actor->flags & MF_FRIEND)
        return lookForMonsters(actor, allaround) || lookForLeader(actor, allaround);
    return P_LookForPlayers(actor, allaround) || lookForMonsters(actor, allaround);
}

//
// P_CheckMissileRange
//
static boolean P_CheckMissileRange(mobj_t* actor)
{
    fixed_t dist;

    if (!P_CheckSight(actor, actor->target))
        return false;

    if (actor->flags & MF_JUSTHIT) {
        // the target just hit the enemy,
        // so fight back! (MBF: a friend hit by a friend only sometimes)
        actor->flags &= ~MF_JUSTHIT;
        if (!P_Rules().mbf)
            return true;
        return !(actor->flags & MF_FRIEND) ||
               (actor->target->health > 0 &&
                (!(actor->target->flags & MF_FRIEND) ||
                 (actor->target->player
                      ? P_Random() > 128
                      : !(actor->target->flags & MF_JUSTHIT) && P_Random() > 128)));
    }

    if (actor->flags & actor->target->flags & MF_FRIEND)
        return false; // (MBF: not at a friend)

    if (actor->reactiontime)
        return false; // do not attack yet

    // OPTIMIZE: get this from a global checksight
    dist =
        P_AproxDistance(actor->x - actor->target->x, actor->y - actor->target->y) - 64 * FRACUNIT;

    if (!actor->info->meleestate)
        dist -= 128 * FRACUNIT; // no melee attack, so fire more

    dist >>= 16;

    // By MBF21's flags (the arch-vile's, revenant's, cyberdemon's, spider
    // mastermind's and lost soul's by default).
    if (actor->flags2 & MF2_SHORTMRANGE) {
        if (dist > 14 * 64)
            return false; // too far away
    }

    if (actor->flags2 & MF2_LONGMELEE) {
        if (dist < 196)
            return false; // close for fist attack
    }

    if (actor->flags2 & MF2_RANGEHALF)
        dist >>= 1;

    if (dist > 200)
        dist = 200;

    if ((actor->flags2 & MF2_HIGHERMPROB) && dist > 160)
        dist = 160;

    if (P_Random() < dist)
        return false;

    if (hitFriend(actor))
        return false; // (MBF: a friend is in the way)

    return true;
}


//
// P_Move
// Move in the current direction,
// returns false if the move is blocked.
//
static fixed_t xspeed[8] = {FRACUNIT, 47000, 0, -47000, -FRACUNIT, -47000, 0, 47000};
static fixed_t yspeed[8] = {0, 47000, FRACUNIT, 47000, 0, -47000, -FRACUNIT, -47000};


static boolean P_Move(mobj_t* actor)
{
    fixed_t tryx;
    fixed_t tryy;

    line_t* ld;

    // warning: 'catch', 'throw', and 'try'
    // are all C++ reserved words
    boolean try_ok;
    boolean good;

    if (actor->movedir == DI_NODIR)
        return false;

    if ((unsigned)actor->movedir >= 8)
        I_Error("Weird actor->movedir!");

    // MBF: on ice a monster's steps push it along; in mud they are short.
    int movefactor = ORIG_FRICTION_FACTOR;
    fixed_t friction = ORIG_FRICTION;
    if (P_Rules().mbf && P_Rules().options.monsterFriction) {
        friction = P_GetFriction(actor, &movefactor);
        movefactor = P_GetMoveFactor(actor);
    }
    fixed_t speed = actor->info->speed;
    if (friction < ORIG_FRICTION) {
        speed = ((ORIG_FRICTION_FACTOR - (ORIG_FRICTION_FACTOR - movefactor) / 2) * speed) /
                ORIG_FRICTION_FACTOR;
        if (!speed)
            speed = 1;
    }
    const fixed_t origx = actor->x;
    const fixed_t origy = actor->y;
    const fixed_t deltax = speed * xspeed[actor->movedir];
    const fixed_t deltay = speed * yspeed[actor->movedir];
    tryx = actor->x + deltax;
    tryy = actor->y + deltay;

    try_ok = P_TryMove(actor, tryx, tryy);
    if (try_ok && friction > ORIG_FRICTION) {
        actor->x = origx;
        actor->y = origy;
        const fixed_t push = movefactor * (FRACUNIT / ORIG_FRICTION_FACTOR / 4);
        actor->momx += FixedMul(deltax, push);
        actor->momy += FixedMul(deltay, push);
    }

    if (!try_ok) {
        // open any specials
        if (actor->flags & MF_FLOAT && floatok) {
            // must adjust height
            if (actor->z < tmfloorz)
                actor->z += FLOATSPEED;
            else
                actor->z -= FLOATSPEED;

            actor->flags |= MF_INFLOAT;
            return true;
        }

        if (!numspechit)
            return false;

        actor->movedir = DI_NODIR;
        good = false;
        int which = 0; // MBF: 1 the line in the way, 2 another
        while (numspechit--) {
            ld = spechit[numspechit];
            // if the special is not a door
            // that can be opened,
            // return false
            if (P_UseSpecialLine(actor, ld, 0)) {
                good = true;
                which |= ld == blockline ? 1 : 2;
            }
        }
        // MBF: a monster at a door it opened sometimes turns away instead of
        // getting stuck in its track.
        if (good && P_Rules().mbf && !P_Rules().options.compDoorstuck)
            return (P_Random() >= 230) ^ (which & 1);
        return good;
    } else {
        actor->flags &= ~MF_INFLOAT;
    }


    if (!(actor->flags & MF_FLOAT))
        actor->z = actor->floorz;
    return true;
}


// Whether a crushing ceiling over the thing's sector is coming down (-1)
// or going up (1).
static int underDamage(const mobj_t* actor)
{
    sector_t* sec = actor->subsector->sector;
    const auto* th = static_cast<const thinker_t*>(P_CeilingData(sec));
    if (th && th->kind == ThinkerKind::Ceiling)
        return reinterpret_cast<const ceiling_t*>(th)->direction;
    return 0;
}

// MBF's step: as P_Move, then a monster riding its target's lift stays on
// it, and one under a crusher gets out.
static boolean smartMove(mobj_t* actor)
{
    if (!P_Rules().mbf)
        return P_Move(actor);
    const MbfOptions& opt = P_Rules().options;
    mobj_t* target = actor->target;
    const bool stayOnLift = !opt.compStaylift && target && target->health > 0 &&
                            target->subsector->sector->tag == actor->subsector->sector->tag &&
                            onLift(actor);
    const int wasUnder = opt.avoidHazards ? underDamage(actor) : 0;
    if (!P_Move(actor))
        return false;
    if (stayOnLift && P_Random() < 230 && !onLift(actor)) {
        actor->movedir = DI_NODIR;
        return true;
    }
    // Stepped under a crusher: back out (always if it is coming down).
    if (opt.avoidHazards && !wasUnder) {
        const int under = underDamage(actor);
        if (under && (under < 0 || P_Random() < 200))
            actor->movedir = DI_NODIR;
    }
    return true;
}


//
// TryWalk
// Attempts to move actor on
// in its current (ob->moveangle) direction.
// If blocked by either a wall or an actor
// returns FALSE
// If move is either clear or blocked only by a door,
// returns TRUE and sets...
// If a door is in the way,
// an OpenDoor call is made to start it opening.
//
static boolean P_TryWalk(mobj_t* actor)
{
    if (!smartMove(actor)) {
        return false;
    }

    actor->movecount = P_Random() & 15;
    return true;
}


// MBF21: the way away from the drops at the monster's edges (zero if
// none).
static fixed_t g_dropoffDx;
static fixed_t g_dropoffDy;
static fixed_t g_dropoffFloor;
static fixed_t g_dropoffBox[4];

static boolean PIT_AvoidDropoff(line_t* line)
{
    if (line->backsector && g_dropoffBox[BOXRIGHT] > line->bbox[BOXLEFT] &&
        g_dropoffBox[BOXLEFT] < line->bbox[BOXRIGHT] &&
        g_dropoffBox[BOXTOP] > line->bbox[BOXBOTTOM] &&
        g_dropoffBox[BOXBOTTOM] < line->bbox[BOXTOP] && P_BoxOnLineSide(g_dropoffBox, line) == -1) {
        const fixed_t front = line->frontsector->floorheight;
        const fixed_t back = line->backsector->floorheight;
        angle_t angle;
        if (back == g_dropoffFloor && front < g_dropoffFloor - FRACUNIT * 24)
            angle = R_PointToAngle2(0, 0, line->dx, line->dy); // front side drops off
        else if (front == g_dropoffFloor && back < g_dropoffFloor - FRACUNIT * 24)
            angle = R_PointToAngle2(line->dx, line->dy, 0, 0); // back side drops off
        else
            return true;
        g_dropoffDx -= finesine[angle >> ANGLETOFINESHIFT] * 32;
        g_dropoffDy += finecosine[angle >> ANGLETOFINESHIFT] * 32;
    }
    return true;
}

static bool avoidDropoff(mobj_t* actor)
{
    g_dropoffBox[BOXTOP] = actor->y + actor->radius;
    g_dropoffBox[BOXBOTTOM] = actor->y - actor->radius;
    g_dropoffBox[BOXRIGHT] = actor->x + actor->radius;
    g_dropoffBox[BOXLEFT] = actor->x - actor->radius;
    const int yh = (g_dropoffBox[BOXTOP] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    const int yl = (g_dropoffBox[BOXBOTTOM] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    const int xh = (g_dropoffBox[BOXRIGHT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    const int xl = (g_dropoffBox[BOXLEFT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    g_dropoffFloor = actor->z;
    g_dropoffDx = g_dropoffDy = 0;
    R_NewValidCount();
    for (int bx = xl; bx <= xh; bx++)
        for (int by = yl; by <= yh; by++)
            P_BlockLinesIterator(bx, by, PIT_AvoidDropoff);
    return (g_dropoffDx | g_dropoffDy) != 0;
}

static void newChaseDir(mobj_t* actor)
{
    fixed_t deltax;
    fixed_t deltay;

    dirtype_t d[3];

    int tdir;
    dirtype_t olddir;

    dirtype_t turnaround;

    if (!actor->target)
        I_Error("P_NewChaseDir: called with no target");

    olddir = static_cast<dirtype_t>(actor->movedir);
    turnaround = opposite[olddir];

    deltax = actor->target->x - actor->x;
    deltay = actor->target->y - actor->y;

    if (P_Rules().mbf) {
        actor->strafecount = 0;
        const MbfOptions& opt = P_Rules().options;
        // MBF21: a monster standing at a drop it could fall from steps away
        // from it first.
        if (P_Rules().mbf21 && actor->floorz - actor->dropoffz > FRACUNIT * 24 &&
            actor->z <= actor->floorz && !(actor->flags & (MF_DROPOFF | MF_FLOAT)) &&
            avoidDropoff(actor)) {
            deltax = g_dropoffDx;
            deltay = g_dropoffDy;
            actor->movecount = 1;
        }
        mobj_t* target = actor->target;
        const fixed_t dist = P_AproxDistance(deltax, deltay);
        if (actor->flags & target->flags & MF_FRIEND) {
            // A friend keeps its distance from its leader, unless the leader
            // rides a lift (or it is under a crusher).
            if (opt.friendDistance << FRACBITS > dist && !onLift(target) && !underDamage(actor)) {
                deltax = -deltax;
                deltay = -deltay;
            }
        } else if (target->health > 0 && (actor->flags ^ target->flags) & MF_FRIEND &&
                   opt.monsterBacking && actor->info->missilestate && actor->type != MT_SKULL &&
                   ((!target->info->missilestate && dist < target->info->meleerange * 2) ||
                    (target->player && dist < target->info->meleerange * 3 &&
                     (weaponinfo[target->player->readyweapon].flags & WPF_FLEEMELEE)))) {
            // A ranged monster backs off from a melee attacker, facing it.
            actor->strafecount = P_Random() & 15;
            deltax = -deltax;
            deltay = -deltay;
        }
    }

    if (deltax > 10 * FRACUNIT)
        d[1] = DI_EAST;
    else if (deltax < -10 * FRACUNIT)
        d[1] = DI_WEST;
    else
        d[1] = DI_NODIR;

    if (deltay < -10 * FRACUNIT)
        d[2] = DI_SOUTH;
    else if (deltay > 10 * FRACUNIT)
        d[2] = DI_NORTH;
    else
        d[2] = DI_NODIR;

    // try direct route
    if (d[1] != DI_NODIR && d[2] != DI_NODIR) {
        actor->movedir = diags[((deltay < 0) << 1) + (deltax > 0)];
        if (actor->movedir != turnaround && P_TryWalk(actor))
            return;
    }

    // try other directions
    if (P_Random() > 200 || abs(deltay) > abs(deltax)) {
        tdir = d[1];
        d[1] = d[2];
        d[2] = static_cast<dirtype_t>(tdir);
    }

    if (d[1] == turnaround)
        d[1] = DI_NODIR;
    if (d[2] == turnaround)
        d[2] = DI_NODIR;

    if (d[1] != DI_NODIR) {
        actor->movedir = d[1];
        if (P_TryWalk(actor)) {
            // either moved forward or attacked
            return;
        }
    }

    if (d[2] != DI_NODIR) {
        actor->movedir = d[2];

        if (P_TryWalk(actor))
            return;
    }

    // there is no direct path to the player,
    // so pick another direction.
    if (olddir != DI_NODIR) {
        actor->movedir = olddir;

        if (P_TryWalk(actor))
            return;
    }

    // randomly determine direction of search
    if (P_Random() & 1) {
        for (tdir = DI_EAST; tdir <= DI_SOUTHEAST; tdir++) {
            if (tdir != turnaround) {
                actor->movedir = tdir;

                if (P_TryWalk(actor))
                    return;
            }
        }
    } else {
        for (tdir = DI_SOUTHEAST; tdir != (DI_EAST - 1); tdir--) {
            if (tdir != turnaround) {
                actor->movedir = tdir;

                if (P_TryWalk(actor))
                    return;
            }
        }
    }

    if (turnaround != DI_NODIR) {
        actor->movedir = turnaround;
        if (P_TryWalk(actor))
            return;
    }

    actor->movedir = DI_NODIR; // can not move
}

static void P_NewChaseDir(mobj_t* actor)
{
    newChaseDir(actor);
    if (actor->strafecount)
        actor->movecount = actor->strafecount;
}


//
// P_LookForPlayers
// If allaround is false, only look 180 degrees in front.
// Returns true if a player is targeted.
//
static boolean P_LookForPlayers(mobj_t* actor, boolean allaround)
{
    int c;
    int stop;
    player_t* player;
    sector_t* sector;
    angle_t an;
    fixed_t dist;

    sector = actor->subsector->sector;

    c = 0;
    stop = (actor->lastlook - 1) & 3;

    for (;; actor->lastlook = (actor->lastlook + 1) & 3) {
        if (!G_Session().playeringame[actor->lastlook])
            continue;

        if (c++ == 2 || actor->lastlook == stop) {
            // done looking
            return false;
        }

        player = &players[actor->lastlook];

        if (player->health <= 0)
            continue; // dead

        if (!P_CheckSight(actor, player->mo))
            continue; // out of sight

        if (!allaround) {
            an = R_PointToAngle2(actor->x, actor->y, player->mo->x, player->mo->y) - actor->angle;

            if (an > ANG90 && an < ANG270) {
                dist = P_AproxDistance(player->mo->x - actor->x, player->mo->y - actor->y);
                // if real close, react anyway
                if (dist > MELEERANGE)
                    continue; // behind back
            }
        }

        actor->target = player->mo;
        return true;
    }

    return false;
}


//
// A_KeenDie
// DOOM II special, map 32.
// Uses special tag 666.
//
void A_KeenDie(mobj_t* mo)
{
    line_t junk;

    A_Fall(mo);

    // scan the remaining thinkers
    // to see if all Keens are dead
    for (const mobj_t* mo2 : P_Mobjs()) {
        if (mo2 != mo && mo2->type == mo->type && mo2->health > 0) {
            // other Keen not dead
            return;
        }
    }

    junk.tag = 666;
    EV_DoDoor(&junk, open);
}


//
// ACTION ROUTINES
//

//
// A_Look
// Stay in state until a player is sighted.
//
void A_Look(mobj_t* actor)
{
    mobj_t* targ;

    actor->threshold = 0; // any shot will wake up
    targ = actor->subsector->sector->soundtarget;

    if (P_Rules().mbf) {
        // MBF: friends look for enemies first; others go by sound, then
        // sight of players and friends.
        actor->pursuecount = 0;
        const bool friendly = (actor->flags & MF_FRIEND) != 0;
        if (friendly && lookForTargets(actor, false))
            goto seeyou;
        if (targ && (targ->flags & MF_SHOOTABLE)) {
            actor->target = targ;
            if (!(actor->flags & MF_AMBUSH) || P_CheckSight(actor, targ))
                goto seeyou;
        }
        if (friendly || !lookForTargets(actor, false))
            return;
        goto seeyou;
    }

    if (targ && (targ->flags & MF_SHOOTABLE)) {
        actor->target = targ;

        if (actor->flags & MF_AMBUSH) {
            if (P_CheckSight(actor, actor->target))
                goto seeyou;
        } else
            goto seeyou;
    }


    if (!P_LookForPlayers(actor, false))
        return;

    // go into chase state
seeyou:
    if (actor->info->seesound) {
        int sound;

        switch (actor->info->seesound) {
        case sfx_posit1:
        case sfx_posit2:
        case sfx_posit3:
            sound = sfx_posit1 + P_Random() % 3;
            break;

        case sfx_bgsit1:
        case sfx_bgsit2:
            sound = sfx_bgsit1 + P_Random() % 2;
            break;

        default:
            sound = actor->info->seesound;
            break;
        }

        if (actor->flags2 & (MF2_FULLVOLSOUNDS | MF2_BOSS)) {
            // full volume
            S_StartSound(nullptr, sound);
        } else
            S_StartSound(actor, sound);
    }

    P_SetMobjState(actor, static_cast<statenum_t>(actor->info->seestate));
}


//
// A_Chase
// Actor has a melee attack,
// so it tries to close as fast as possible
//
void A_Chase(mobj_t* actor)
{
    int delta;

    if (actor->reactiontime)
        actor->reactiontime--;


    // modify target threshold
    if (actor->threshold) {
        if (!actor->target || actor->target->health <= 0) {
            actor->threshold = 0;
        } else
            actor->threshold--;
    }

    // turn towards movement direction if not there yet (MBF: a monster
    // backing off keeps facing its target)
    if (actor->strafecount) {
        A_FaceTarget(actor);
    } else if (actor->movedir < 8) {
        actor->angle &= (7 << 29);
        delta = actor->angle - (actor->movedir << 29);

        if (delta > 0)
            actor->angle -= ANG90 / 2;
        else if (delta < 0)
            actor->angle += ANG90 / 2;
    }

    if (!actor->target || !(actor->target->flags & MF_SHOOTABLE)) {
        // look for a new target
        if (P_Rules().mbf ? lookForTargets(actor, true) : P_LookForPlayers(actor, true))
            return; // got a new target

        P_SetMobjState(actor, static_cast<statenum_t>(actor->info->spawnstate));
        return;
    }

    // do not attack twice in a row
    if (actor->flags & MF_JUSTATTACKED) {
        actor->flags &= ~MF_JUSTATTACKED;
        if (G_Session().gameskill != sk_nightmare && !D_Options().fastparm)
            P_NewChaseDir(actor);
        return;
    }

    // check for melee attack
    if (actor->info->meleestate && P_CheckMeleeRange(actor)) {
        if (actor->info->attacksound)
            S_StartSound(actor, actor->info->attacksound);

        P_SetMobjState(actor, static_cast<statenum_t>(actor->info->meleestate));
        // (MBF: a melee-only monster checks its target again next.)
        if (P_Rules().mbf && !actor->info->missilestate)
            actor->flags |= MF_JUSTHIT;
        return;
    }

    // check for missile attack
    if (actor->info->missilestate) {
        if (G_Session().gameskill < sk_nightmare && !D_Options().fastparm && actor->movecount) {
            goto nomissile;
        }

        if (!P_CheckMissileRange(actor))
            goto nomissile;

        P_SetMobjState(actor, static_cast<statenum_t>(actor->info->missilestate));
        actor->flags |= MF_JUSTATTACKED;
        return;
    }

    // ?
nomissile:
    // possibly choose another target
    if (P_Rules().mbf) {
        // MBF: now and then a target is given up for another (MBF21's
        // pursuit: only once it dies); a melee friend returns to its player.
        if (!actor->threshold) {
            if (P_Rules().options.helpFriends && helpFriend(actor)) {
                return;
            } else if (actor->pursuecount) {
                actor->pursuecount--;
            } else {
                actor->pursuecount = BASETHRESHOLD;
                mobj_t* t = actor->target;
                const bool keep =
                    t && t->health > 0 &&
                    ((P_Rules().options.compPursuit && !G_Session().netgame) ||
                     (((t->flags ^ actor->flags) & MF_FRIEND ||
                       (!(actor->flags & MF_FRIEND) && P_Rules().options.monsterInfighting)) &&
                      P_CheckSight(actor, t)));
                if (!keep && lookForTargets(actor, true))
                    return;
                if (!actor->info->missilestate && (actor->flags & MF_FRIEND)) {
                    if (actor->flags & MF_JUSTHIT)
                        actor->flags &= ~MF_JUSTHIT;
                    else if (lookForLeader(actor, true))
                        return;
                }
            }
        }
    } else if (G_Session().netgame && !actor->threshold && !P_CheckSight(actor, actor->target)) {
        if (P_LookForPlayers(actor, true))
            return; // got a new target
    }

    // chase towards player
    if (actor->strafecount)
        actor->strafecount--;
    if (--actor->movecount < 0 || !smartMove(actor)) {
        P_NewChaseDir(actor);
    }

    // make active sound
    if (actor->info->activesound && P_Random() < 3) {
        S_StartSound(actor, actor->info->activesound);
    }
}


//
// A_FaceTarget
//
void A_FaceTarget(mobj_t* actor)
{
    if (!actor->target)
        return;

    actor->flags &= ~MF_AMBUSH;

    actor->angle = R_PointToAngle2(actor->x, actor->y, actor->target->x, actor->target->y);

    if (actor->target->flags & MF_SHADOW)
        actor->angle += (P_Random() - P_Random()) << 21;
}


//
// A_PosAttack
//
void A_PosAttack(mobj_t* actor)
{
    int angle;
    int damage;
    int slope;

    if (!actor->target)
        return;

    A_FaceTarget(actor);
    angle = actor->angle;
    slope = P_AimLineAttack(actor, angle, MISSILERANGE);

    S_StartSound(actor, sfx_pistol);
    angle += (P_Random() - P_Random()) << 20;
    damage = ((P_Random() % 5) + 1) * 3;
    P_LineAttack(actor, angle, MISSILERANGE, slope, damage);
}

void A_SPosAttack(mobj_t* actor)
{
    int i;
    int angle;
    int bangle;
    int damage;
    int slope;

    if (!actor->target)
        return;

    S_StartSound(actor, sfx_shotgn);
    A_FaceTarget(actor);
    bangle = actor->angle;
    slope = P_AimLineAttack(actor, bangle, MISSILERANGE);

    for (i = 0; i < 3; i++) {
        angle = bangle + ((P_Random() - P_Random()) << 20);
        damage = ((P_Random() % 5) + 1) * 3;
        P_LineAttack(actor, angle, MISSILERANGE, slope, damage);
    }
}

void A_CPosAttack(mobj_t* actor)
{
    int angle;
    int bangle;
    int damage;
    int slope;

    if (!actor->target)
        return;

    S_StartSound(actor, sfx_shotgn);
    A_FaceTarget(actor);
    bangle = actor->angle;
    slope = P_AimLineAttack(actor, bangle, MISSILERANGE);

    angle = bangle + ((P_Random() - P_Random()) << 20);
    damage = ((P_Random() % 5) + 1) * 3;
    P_LineAttack(actor, angle, MISSILERANGE, slope, damage);
}

void A_CPosRefire(mobj_t* actor)
{
    // keep firing unless target got out of sight
    A_FaceTarget(actor);

    if (P_Random() < 40)
        return;

    if (!actor->target || actor->target->health <= 0 || !P_CheckSight(actor, actor->target)) {
        P_SetMobjState(actor, static_cast<statenum_t>(actor->info->seestate));
    }
}


void A_SpidRefire(mobj_t* actor)
{
    // keep firing unless target got out of sight
    A_FaceTarget(actor);

    if (P_Random() < 10)
        return;

    if (!actor->target || actor->target->health <= 0 || !P_CheckSight(actor, actor->target)) {
        P_SetMobjState(actor, static_cast<statenum_t>(actor->info->seestate));
    }
}

void A_BspiAttack(mobj_t* actor)
{
    if (!actor->target)
        return;

    A_FaceTarget(actor);

    // launch a missile
    P_SpawnMissile(actor, actor->target, MT_ARACHPLAZ);
}


//
// A_TroopAttack
//
void A_TroopAttack(mobj_t* actor)
{
    int damage;

    if (!actor->target)
        return;

    A_FaceTarget(actor);
    if (P_CheckMeleeRange(actor)) {
        S_StartSound(actor, sfx_claw);
        damage = (P_Random() % 8 + 1) * 3;
        P_DamageMobj(actor->target, actor, actor, damage);
        return;
    }


    // launch a missile
    P_SpawnMissile(actor, actor->target, MT_TROOPSHOT);
}


void A_SargAttack(mobj_t* actor)
{
    int damage;

    if (!actor->target)
        return;

    A_FaceTarget(actor);
    if (P_CheckMeleeRange(actor)) {
        damage = ((P_Random() % 10) + 1) * 4;
        P_DamageMobj(actor->target, actor, actor, damage);
    }
}

void A_HeadAttack(mobj_t* actor)
{
    int damage;

    if (!actor->target)
        return;

    A_FaceTarget(actor);
    if (P_CheckMeleeRange(actor)) {
        damage = (P_Random() % 6 + 1) * 10;
        P_DamageMobj(actor->target, actor, actor, damage);
        return;
    }

    // launch a missile
    P_SpawnMissile(actor, actor->target, MT_HEADSHOT);
}

void A_CyberAttack(mobj_t* actor)
{
    if (!actor->target)
        return;

    A_FaceTarget(actor);
    P_SpawnMissile(actor, actor->target, MT_ROCKET);
}


void A_BruisAttack(mobj_t* actor)
{
    int damage;

    if (!actor->target)
        return;

    if (P_CheckMeleeRange(actor)) {
        S_StartSound(actor, sfx_claw);
        damage = (P_Random() % 8 + 1) * 10;
        P_DamageMobj(actor->target, actor, actor, damage);
        return;
    }

    // launch a missile
    P_SpawnMissile(actor, actor->target, MT_BRUISERSHOT);
}


//
// A_SkelMissile
//
void A_SkelMissile(mobj_t* actor)
{
    mobj_t* mo;

    if (!actor->target)
        return;

    A_FaceTarget(actor);
    actor->z += 16 * FRACUNIT; // so missile spawns higher
    mo = P_SpawnMissile(actor, actor->target, MT_TRACER);
    actor->z -= 16 * FRACUNIT; // back to normal

    mo->x += mo->momx;
    mo->y += mo->momy;
    mo->tracer = actor->target;
}

static int TRACEANGLE = 0xc000000;

void A_Tracer(mobj_t* actor)
{
    angle_t exact;
    fixed_t dist;
    fixed_t slope;
    mobj_t* dest;
    mobj_t* th;

    if (G_Session().gametic & 3)
        return;

    // spawn a puff of smoke behind the rocket
    P_SpawnPuff(actor->x, actor->y, actor->z);

    th = P_SpawnMobj(actor->x - actor->momx, actor->y - actor->momy, actor->z, MT_SMOKE);

    th->momz = FRACUNIT;
    th->tics -= P_Random() & 3;
    if (th->tics < 1)
        th->tics = 1;

    // adjust direction
    dest = actor->tracer;

    if (!dest || dest->health <= 0)
        return;

    // change angle
    exact = R_PointToAngle2(actor->x, actor->y, dest->x, dest->y);

    if (exact != actor->angle) {
        if (exact - actor->angle > 0x80000000) {
            actor->angle -= TRACEANGLE;
            if (exact - actor->angle < 0x80000000)
                actor->angle = exact;
        } else {
            actor->angle += TRACEANGLE;
            if (exact - actor->angle > 0x80000000)
                actor->angle = exact;
        }
    }

    exact = actor->angle >> ANGLETOFINESHIFT;
    actor->momx = FixedMul(actor->info->speed, finecosine[exact]);
    actor->momy = FixedMul(actor->info->speed, finesine[exact]);

    // change slope
    dist = P_AproxDistance(dest->x - actor->x, dest->y - actor->y);

    dist = dist / actor->info->speed;

    if (dist < 1)
        dist = 1;
    slope = (dest->z + 40 * FRACUNIT - actor->z) / dist;

    if (slope < actor->momz)
        actor->momz -= FRACUNIT / 8;
    else
        actor->momz += FRACUNIT / 8;
}


void A_SkelWhoosh(mobj_t* actor)
{
    if (!actor->target)
        return;
    A_FaceTarget(actor);
    S_StartSound(actor, sfx_skeswg);
}

void A_SkelFist(mobj_t* actor)
{
    int damage;

    if (!actor->target)
        return;

    A_FaceTarget(actor);

    if (P_CheckMeleeRange(actor)) {
        damage = ((P_Random() % 10) + 1) * 6;
        S_StartSound(actor, sfx_skepch);
        P_DamageMobj(actor->target, actor, actor, damage);
    }
}


//
// PIT_VileCheck
// Detect a corpse that could be raised.
//
static mobj_t* corpsehit;
static mobj_t* vileobj;
static fixed_t viletryx;
static fixed_t viletryy;

// The reach P_HealCorpse adds to a corpse's radius.
static int g_healRadius;

static boolean PIT_VileCheck(mobj_t* thing)
{
    int maxdist;
    boolean check;

    if (!(thing->flags & MF_CORPSE))
        return true; // not a monster

    if (thing->tics != -1)
        return true; // not lying still yet

    if (thing->info->raisestate == S_NULL)
        return true; // monster doesn't have a raise state

    maxdist = thing->info->radius + g_healRadius;

    if (abs(thing->x - viletryx) > maxdist || abs(thing->y - viletryy) > maxdist)
        return true; // not actually touching

    corpsehit = thing;
    corpsehit->momx = corpsehit->momy = 0;
    corpsehit->height <<= 2;
    check = P_CheckPosition(corpsehit, corpsehit->x, corpsehit->y);
    corpsehit->height >>= 2;

    if (!check)
        return true; // doesn't fit here

    return false; // got one, so stop checking
}


//
// P_HealCorpse
// Check for ressurecting a body (the arch-vile's; MBF21's A_HealChase)
//
bool P_HealCorpse(mobj_t* actor, int radius, statenum_t healstate, int healsound)
{
    int xl;
    int xh;
    int yl;
    int yh;

    int bx;
    int by;

    const mobjinfo_t* info;
    mobj_t* temp;

    g_healRadius = radius;
    if (actor->movedir != DI_NODIR) {
        // check for corpses to raise
        viletryx = actor->x + actor->info->speed * xspeed[actor->movedir];
        viletryy = actor->y + actor->info->speed * yspeed[actor->movedir];

        xl = (viletryx - P_Level().bmaporgx - MAXRADIUS * 2) >> MAPBLOCKSHIFT;
        xh = (viletryx - P_Level().bmaporgx + MAXRADIUS * 2) >> MAPBLOCKSHIFT;
        yl = (viletryy - P_Level().bmaporgy - MAXRADIUS * 2) >> MAPBLOCKSHIFT;
        yh = (viletryy - P_Level().bmaporgy + MAXRADIUS * 2) >> MAPBLOCKSHIFT;

        vileobj = actor;
        for (bx = xl; bx <= xh; bx++) {
            for (by = yl; by <= yh; by++) {
                // Call PIT_VileCheck to check
                // whether object is a corpse
                // that canbe raised.
                if (!P_BlockThingsIterator(bx, by, PIT_VileCheck)) {
                    // got one!
                    temp = actor->target;
                    actor->target = corpsehit;
                    A_FaceTarget(actor);
                    actor->target = temp;

                    P_SetMobjState(actor, healstate);
                    S_StartSound(corpsehit, healsound);
                    info = corpsehit->info;

                    P_SetMobjState(corpsehit, static_cast<statenum_t>(info->raisestate));
                    corpsehit->height <<= 2;
                    corpsehit->flags = info->flags;
                    corpsehit->health = info->spawnhealth;
                    corpsehit->target = nullptr;

                    return true;
                }
            }
        }
    }
    return false;
}

//
// A_VileChase
//
void A_VileChase(mobj_t* actor)
{
    if (!P_HealCorpse(actor, mobjinfo[MT_VILE].radius, S_VILE_HEAL1, sfx_slop))
        A_Chase(actor); // Return to normal attack.
}


//
// A_VileStart
//
void A_VileStart(mobj_t* actor)
{
    S_StartSound(actor, sfx_vilatk);
}


//
// A_Fire
// Keep fire in front of player unless out of sight
//
void A_Fire(mobj_t* actor);

void A_StartFire(mobj_t* actor)
{
    S_StartSound(actor, sfx_flamst);
    A_Fire(actor);
}

void A_FireCrackle(mobj_t* actor)
{
    S_StartSound(actor, sfx_flame);
    A_Fire(actor);
}

void A_Fire(mobj_t* actor)
{
    mobj_t* dest;
    unsigned an;

    dest = actor->tracer;
    if (!dest)
        return;

    // don't move it if the vile lost sight
    if (!P_CheckSight(P_SubstNullMobj(actor->target), dest))
        return;

    an = dest->angle >> ANGLETOFINESHIFT;

    P_UnsetThingPosition(actor);
    actor->x = dest->x + FixedMul(24 * FRACUNIT, finecosine[an]);
    actor->y = dest->y + FixedMul(24 * FRACUNIT, finesine[an]);
    actor->z = dest->z;
    P_SetThingPosition(actor);
}


//
// A_VileTarget
// Spawn the hellfire
//
void A_VileTarget(mobj_t* actor)
{
    mobj_t* fog;

    if (!actor->target)
        return;

    A_FaceTarget(actor);

    fog = P_SpawnMobj(actor->target->x, actor->target->x, actor->target->z, MT_FIRE);

    actor->tracer = fog;
    fog->target = actor;
    fog->tracer = actor->target;
    A_Fire(fog);
}


//
// A_VileAttack
//
void A_VileAttack(mobj_t* actor)
{
    mobj_t* fire;
    int an;

    if (!actor->target)
        return;

    A_FaceTarget(actor);

    if (!P_CheckSight(actor, actor->target))
        return;

    S_StartSound(actor, sfx_barexp);
    P_DamageMobj(actor->target, actor, actor, 20);
    actor->target->momz = 1000 * FRACUNIT / actor->target->info->mass;

    an = actor->angle >> ANGLETOFINESHIFT;

    fire = actor->tracer;

    if (!fire)
        return;

    // move the fire between the vile and the player
    fire->x = actor->target->x - FixedMul(24 * FRACUNIT, finecosine[an]);
    fire->y = actor->target->y - FixedMul(24 * FRACUNIT, finesine[an]);
    P_RadiusAttack(fire, actor, 70);
}


//
// Mancubus attack,
// firing three missiles (bruisers)
// in three different directions?
// Doesn't look like it.
//
constexpr auto FATSPREAD = (ANG90 / 8);

void A_FatRaise(mobj_t* actor)
{
    A_FaceTarget(actor);
    S_StartSound(actor, sfx_manatk);
}


void A_FatAttack1(mobj_t* actor)
{
    mobj_t* mo;
    int an;

    A_FaceTarget(actor);
    // Change direction  to ...
    actor->angle += FATSPREAD;
    P_SpawnMissile(actor, P_SubstNullMobj(actor->target), MT_FATSHOT);

    mo = P_SpawnMissile(actor, P_SubstNullMobj(actor->target), MT_FATSHOT);
    mo->angle += FATSPREAD;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul(mo->info->speed, finecosine[an]);
    mo->momy = FixedMul(mo->info->speed, finesine[an]);
}

void A_FatAttack2(mobj_t* actor)
{
    mobj_t* mo;
    int an;

    A_FaceTarget(actor);
    // Now here choose opposite deviation.
    actor->angle -= FATSPREAD;
    P_SpawnMissile(actor, P_SubstNullMobj(actor->target), MT_FATSHOT);

    mo = P_SpawnMissile(actor, P_SubstNullMobj(actor->target), MT_FATSHOT);
    mo->angle -= FATSPREAD * 2;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul(mo->info->speed, finecosine[an]);
    mo->momy = FixedMul(mo->info->speed, finesine[an]);
}

void A_FatAttack3(mobj_t* actor)
{
    mobj_t* mo;
    int an;

    A_FaceTarget(actor);

    mo = P_SpawnMissile(actor, P_SubstNullMobj(actor->target), MT_FATSHOT);
    mo->angle -= FATSPREAD / 2;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul(mo->info->speed, finecosine[an]);
    mo->momy = FixedMul(mo->info->speed, finesine[an]);

    mo = P_SpawnMissile(actor, P_SubstNullMobj(actor->target), MT_FATSHOT);
    mo->angle += FATSPREAD / 2;
    an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul(mo->info->speed, finecosine[an]);
    mo->momy = FixedMul(mo->info->speed, finesine[an]);
}


//
// SkullAttack
// Fly at the player like a missile.
//
constexpr auto SKULLSPEED = (20 * FRACUNIT);

void A_SkullAttack(mobj_t* actor)
{
    mobj_t* dest;
    angle_t an;
    int dist;

    if (!actor->target)
        return;

    dest = actor->target;
    actor->flags |= MF_SKULLFLY;

    S_StartSound(actor, actor->info->attacksound);
    A_FaceTarget(actor);
    an = actor->angle >> ANGLETOFINESHIFT;
    actor->momx = FixedMul(SKULLSPEED, finecosine[an]);
    actor->momy = FixedMul(SKULLSPEED, finesine[an]);
    dist = P_AproxDistance(dest->x - actor->x, dest->y - actor->y);
    dist = dist / SKULLSPEED;

    if (dist < 1)
        dist = 1;
    actor->momz = (dest->z + (dest->height >> 1) - actor->z) / dist;
}


//
// A_PainShootSkull
// Spawn a lost soul and launch it at the target
//
static void A_PainShootSkull(mobj_t* actor, angle_t angle)
{
    fixed_t x;
    fixed_t y;
    fixed_t z;

    mobj_t* newmobj;
    angle_t an;
    int prestep;
    int count;

    // count total number of skull currently on the level
    count = 0;

    for (const mobj_t* other : P_Mobjs())
        if (other->type == MT_SKULL)
            count++;

    // if there are allready 20 skulls on the level,
    // don't spit another one
    if (count > 20)
        return;


    // okay, there's playe for another one
    an = angle >> ANGLETOFINESHIFT;

    prestep = 4 * FRACUNIT + 3 * (actor->info->radius + mobjinfo[MT_SKULL].radius) / 2;

    x = actor->x + FixedMul(prestep, finecosine[an]);
    y = actor->y + FixedMul(prestep, finesine[an]);
    z = actor->z + 8 * FRACUNIT;

    newmobj = P_SpawnMobj(x, y, z, MT_SKULL);

    // Check for movements.
    if (!P_TryMove(newmobj, newmobj->x, newmobj->y)) {
        // kill it immediately
        P_DamageMobj(newmobj, actor, actor, 10000);
        return;
    }

    newmobj->target = actor->target;
    A_SkullAttack(newmobj);
}


//
// A_PainAttack
// Spawn a lost soul and launch it at the target
//
void A_PainAttack(mobj_t* actor)
{
    if (!actor->target)
        return;

    A_FaceTarget(actor);
    A_PainShootSkull(actor, actor->angle);
}


void A_PainDie(mobj_t* actor)
{
    A_Fall(actor);
    A_PainShootSkull(actor, actor->angle + ANG90);
    A_PainShootSkull(actor, actor->angle + ANG180);
    A_PainShootSkull(actor, actor->angle + ANG270);
}


void A_Scream(mobj_t* actor)
{
    int sound;

    switch (actor->info->deathsound) {
    case 0:
        return;

    case sfx_podth1:
    case sfx_podth2:
    case sfx_podth3:
        sound = sfx_podth1 + P_Random() % 3;
        break;

    case sfx_bgdth1:
    case sfx_bgdth2:
        sound = sfx_bgdth1 + P_Random() % 2;
        break;

    default:
        sound = actor->info->deathsound;
        break;
    }

    // Check for bosses.
    if (actor->flags2 & (MF2_FULLVOLSOUNDS | MF2_BOSS)) {
        // full volume
        S_StartSound(nullptr, sound);
    } else
        S_StartSound(actor, sound);
}


void A_XScream(mobj_t* actor)
{
    S_StartSound(actor, sfx_slop);
}

void A_Pain(mobj_t* actor)
{
    if (actor->info->painsound)
        S_StartSound(actor, actor->info->painsound);
}


void A_Fall(mobj_t* actor)
{
    // actor is on ground, it can be walked over
    actor->flags &= ~MF_SOLID;

    // So change this if corpse objects
    // are meant to be obstacles.
}


//
// A_Explode
//
void A_Explode(mobj_t* thingy)
{
    P_RadiusAttack(thingy, thingy->target, 128);
}


//
// A_BossDeath
// Possibly trigger special effects
// if on first boss level
//
void A_BossDeath(mobj_t* mo)
{
    line_t junk;
    int i;

    // UMAPINFO's boss actions replace the original game's on the map.
    if (const MapInfo* info = G_MapInfo(G_Session().gameepisode, G_Session().gamemap);
        info && (info->bossActionClear || !info->bossActions.empty())) {
        const bool mine =
            std::any_of(info->bossActions.begin(), info->bossActions.end(),
                        [mo](const BossAction& a) { return a.thingType == mo->type; });
        if (!mine)
            return;
        for (i = 0; i < MAXPLAYERS; i++)
            if (G_Session().playeringame[i] && players[i].health > 0)
                break;
        if (i == MAXPLAYERS)
            return; // no one left alive
        for (const mobj_t* other : P_Mobjs())
            if (other != mo && other->type == mo->type && other->health > 0)
                return; // others of its kind still alive
        for (const BossAction& a : info->bossActions)
            if (a.thingType == mo->type)
                P_BossLineAction(mo, a.special, a.tag);
        return;
    }

    if (D_Game().gamemode == commercial) {
        if (G_Session().gamemap != 7)
            return;

        if (!(mo->flags2 & (MF2_MAP07BOSS1 | MF2_MAP07BOSS2)))
            return;
    } else if (P_PlaysVersion(GameVersion::Doom19)) {
        // Registered Doom's v1.9: any death on a map 8 (Ultimate Doom
        // added each episode's own boss), a baron's only in episode 1.
        if (G_Session().gamemap != 8)
            return;
        if (mo->type == MT_BRUISER && G_Session().gameepisode != 1)
            return;
    } else {
        switch (G_Session().gameepisode) {
        case 1:
            if (G_Session().gamemap != 8)
                return;

            if (!(mo->flags2 & MF2_E1M8BOSS))
                return;
            break;

        case 2:
            if (G_Session().gamemap != 8)
                return;

            if (!(mo->flags2 & MF2_E2M8BOSS))
                return;
            break;

        case 3:
            if (G_Session().gamemap != 8)
                return;

            if (!(mo->flags2 & MF2_E3M8BOSS))
                return;

            break;

        case 4:
            switch (G_Session().gamemap) {
            case 6:
                if (!(mo->flags2 & MF2_E4M6BOSS))
                    return;
                break;

            case 8:
                if (!(mo->flags2 & MF2_E4M8BOSS))
                    return;
                break;

            default:
                return;
                break;
            }
            break;

        default:
            if (G_Session().gamemap != 8)
                return;
            break;
        }
    }


    // make sure there is a player alive for victory
    for (i = 0; i < MAXPLAYERS; i++)
        if (G_Session().playeringame[i] && players[i].health > 0)
            break;

    if (i == MAXPLAYERS)
        return; // no one left alive, so do not end game

    // scan the remaining thinkers to see
    // if all bosses are dead
    for (const mobj_t* mo2 : P_Mobjs()) {
        if (mo2 != mo && mo2->type == mo->type && mo2->health > 0) {
            // other boss not dead
            return;
        }
    }

    // victory!
    if (D_Game().gamemode == commercial) {
        if (G_Session().gamemap == 7) {
            if (mo->flags2 & MF2_MAP07BOSS1) {
                junk.tag = 666;
                EV_DoFloor(&junk, lowerFloorToLowest);
                return;
            }

            if (mo->flags2 & MF2_MAP07BOSS2) {
                junk.tag = 667;
                EV_DoFloor(&junk, raiseToTexture);
                return;
            }
        }
    } else {
        switch (G_Session().gameepisode) {
        case 1:
            junk.tag = 666;
            EV_DoFloor(&junk, lowerFloorToLowest);
            return;
            break;

        case 4:
            switch (G_Session().gamemap) {
            case 6:
                junk.tag = 666;
                EV_DoDoor(&junk, blazeOpen);
                return;
                break;

            case 8:
                junk.tag = 666;
                EV_DoFloor(&junk, lowerFloorToLowest);
                return;
                break;
            }
        }
    }

    G_ExitLevel();
}


void A_Hoof(mobj_t* mo)
{
    S_StartSound(mo, sfx_hoof);
    A_Chase(mo);
}

void A_Metal(mobj_t* mo)
{
    S_StartSound(mo, sfx_metal);
    A_Chase(mo);
}

void A_BabyMetal(mobj_t* mo)
{
    S_StartSound(mo, sfx_bspwlk);
    A_Chase(mo);
}

void A_OpenShotgun2(player_t* player, pspdef_t* psp)
{
    S_StartSound(player->mo, sfx_dbopn);
}

void A_LoadShotgun2(player_t* player, pspdef_t* psp)
{
    S_StartSound(player->mo, sfx_dbload);
}

void A_ReFire(player_t* player, pspdef_t* psp);

void A_CloseShotgun2(player_t* player, pspdef_t* psp)
{
    S_StartSound(player->mo, sfx_dbcls);
    A_ReFire(player, psp);
}


static mobj_t* braintargets[32];
static int numbraintargets;
static int braintargeton;

void A_BrainAwake(mobj_t* mo)
{
    // find all the target spots
    numbraintargets = 0;
    braintargeton = 0;

    for (mobj_t* m : P_Mobjs()) {
        if (m->type == MT_BOSSTARGET) {
            braintargets[numbraintargets] = m;
            numbraintargets++;
        }
    }

    S_StartSound(nullptr, sfx_bossit);
}


void A_BrainPain(mobj_t* mo)
{
    S_StartSound(nullptr, sfx_bospn);
}


void A_BrainScream(mobj_t* mo)
{
    int x;
    int y;
    int z;
    mobj_t* th;

    for (x = mo->x - 196 * FRACUNIT; x < mo->x + 320 * FRACUNIT; x += FRACUNIT * 8) {
        y = mo->y - 320 * FRACUNIT;
        z = 128 + P_Random() * 2 * FRACUNIT;
        th = P_SpawnMobj(x, y, z, MT_ROCKET);
        th->momz = P_Random() * 512;

        P_SetMobjState(th, S_BRAINEXPLODE1);

        th->tics -= P_Random() & 7;
        if (th->tics < 1)
            th->tics = 1;
    }

    S_StartSound(nullptr, sfx_bosdth);
}


void A_BrainExplode(mobj_t* mo)
{
    int x;
    int y;
    int z;
    mobj_t* th;

    x = mo->x + (P_Random() - P_Random()) * 2048;
    y = mo->y;
    z = 128 + P_Random() * 2 * FRACUNIT;
    th = P_SpawnMobj(x, y, z, MT_ROCKET);
    th->momz = P_Random() * 512;

    P_SetMobjState(th, S_BRAINEXPLODE1);

    th->tics -= P_Random() & 7;
    if (th->tics < 1)
        th->tics = 1;
}


void A_BrainDie(mobj_t* mo)
{
    G_ExitLevel();
}

void A_BrainSpit(mobj_t* mo)
{
    mobj_t* targ;
    mobj_t* newmobj;

    static int easy = 0;
    PER_GAME(easy);

    easy ^= 1;
    if (G_Session().gameskill <= sk_easy && (!easy))
        return;

    // shoot a cube at current target
    targ = braintargets[braintargeton];
    braintargeton = (braintargeton + 1) % numbraintargets;

    // spawn brain missile
    newmobj = P_SpawnMissile(mo, targ, MT_SPAWNSHOT);
    newmobj->target = targ;
    newmobj->reactiontime = ((targ->y - mo->y) / newmobj->momy) / newmobj->state->tics;

    S_StartSound(nullptr, sfx_bospit);
}


void A_SpawnFly(mobj_t* mo);

// travelling cube sound
void A_SpawnSound(mobj_t* mo)
{
    S_StartSound(mo, sfx_boscub);
    A_SpawnFly(mo);
}

void A_SpawnFly(mobj_t* mo)
{
    mobj_t* newmobj;
    mobj_t* fog;
    mobj_t* targ;
    int r;
    mobjtype_t type;

    if (--mo->reactiontime)
        return; // still flying

    targ = P_SubstNullMobj(mo->target);

    // First spawn teleport fog.
    fog = P_SpawnMobj(targ->x, targ->y, targ->z, MT_SPAWNFIRE);
    S_StartSound(fog, sfx_telept);

    // Randomly select monster to spawn.
    r = P_Random();

    // Probability distribution (kind of :),
    // decreasing likelihood.
    if (r < 50)
        type = MT_TROOP;
    else if (r < 90)
        type = MT_SERGEANT;
    else if (r < 120)
        type = MT_SHADOWS;
    else if (r < 130)
        type = MT_PAIN;
    else if (r < 160)
        type = MT_HEAD;
    else if (r < 162)
        type = MT_VILE;
    else if (r < 172)
        type = MT_UNDEAD;
    else if (r < 192)
        type = MT_BABY;
    else if (r < 222)
        type = MT_FATSO;
    else if (r < 246)
        type = MT_KNIGHT;
    else
        type = MT_BRUISER;

    newmobj = P_SpawnMobj(targ->x, targ->y, targ->z, type);
    if (P_LookForPlayers(newmobj, true))
        P_SetMobjState(newmobj, static_cast<statenum_t>(newmobj->info->seestate));

    // telefrag anything in this spot
    P_TeleportMove(newmobj, newmobj->x, newmobj->y);

    // remove self (i.e., cube).
    P_RemoveMobj(mo);
}


void A_PlayerScream(mobj_t* mo)
{
    // Default death sound.
    int sound = sfx_pldeth;

    if ((D_Game().gamemode == commercial) && (mo->health < -50)) {
        // IF THE PLAYER DIES
        // LESS THAN -50% WITHOUT GIBBING
        sound = sfx_pdiehi;
    }

    S_StartSound(mo, sound);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(vileobj, g_dropoffDx, g_dropoffDy, soundtarget, braintargets, g_dropoffBox, g_healRadius,
         braintargeton, g_dropoffFloor, g_seekAllAround, numbraintargets, g_seeker, viletryx,
         viletryy, corpsehit);

} // namespace engine
