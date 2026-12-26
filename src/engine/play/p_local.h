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
//	The playsim's own declarations, shared by the files of play/ only;
//	the rest of the engine uses play/p_play.h.
//
//-----------------------------------------------------------------------------


#pragma once

#include <vector>

#include "play/p_play.h"
#include "render/r_local.h"
#include "play/p_spec.h"

namespace engine {


constexpr auto FLOATSPEED = (FRACUNIT * 4);


constexpr auto VIEWHEIGHT = (41 * FRACUNIT);

// mapblocks are used to check movement
// against lines and things

constexpr auto MAPBLOCKSIZE = (MAPBLOCKUNITS * FRACUNIT);
constexpr auto MAPBLOCKSHIFT = (FRACBITS + 7);
constexpr auto MAPBMASK = (MAPBLOCKSIZE - 1);
constexpr auto MAPBTOFRAC = (MAPBLOCKSHIFT - FRACBITS);


// MAXRADIUS is for precalculated sector block boxes
// the spider demon is larger,
// but we do not have any moving sectors nearby
constexpr auto MAXRADIUS = 32 * FRACUNIT;

constexpr auto GRAVITY = FRACUNIT;
constexpr auto MAXMOVE = (30 * FRACUNIT);

constexpr auto USERANGE = (64 * FRACUNIT);
constexpr auto MELEERANGE = (64 * FRACUNIT);
constexpr auto MISSILERANGE = (32 * 64 * FRACUNIT);

// follow a player exlusively for 3 seconds
constexpr auto BASETHRESHOLD = 100;


//
// P_TICK
//


void P_InitThinkers();
void P_AddThinker(thinker_t* thinker);
void P_RemoveThinker(thinker_t* thinker);


//
// P_PSPR
//
void P_SetupPsprites(player_t* curplayer);
void P_MovePsprites(player_t* curplayer);
void P_DropWeapon(player_t* player);


//
// P_USER
//


//
// P_MOBJ
//
constexpr auto ONFLOORZ = MININT;
constexpr auto ONCEILINGZ = MAXINT;

// Time interval for item respawning.
constexpr auto ITEMQUESIZE = 128;

extern int iquehead;
extern int iquetail;


void P_RespawnSpecials();


boolean P_SetMobjState(mobj_t* mobj, statenum_t state);
// Special lines crossed by one move (spechit[]): the original games had
// room for 8; there is room for as many as a move crosses.
constexpr int MAXSPECIALCROSS = 8;

void P_MobjThinker(mobj_t* mobj);

// PREDICTION (play/p_predict): the movement alone of P_PlayerThink and
// P_MobjThinker; p_user's onground, and the move code's globals
// (p_map, p_maputl), kept and put back round a prediction.
void P_PlayerMoveOnly(player_t* player);
void P_MobjMoveOnly(mobj_t* mobj);
boolean P_Onground();
void P_SetOnground(boolean value);
void P_MapKeepMoveState();
void P_MapRestoreMoveState();
void P_MapUtilKeepMoveState();
void P_MapUtilRestoreMoveState();

// The things changed (one added, removed, freed; its side, MF_FRIEND, or
// whether it counts as a kill changed): lists made from them all are made
// again. P_ThingsGeneration moves with each.
void P_ThingsChanged();
unsigned P_ThingsGeneration();


void P_SpawnPuff(fixed_t x, fixed_t y, fixed_t z);
// `bleeder`: whose blood (its Blood color); null: red.
void P_SpawnBlood(fixed_t x, fixed_t y, fixed_t z, int damage, const mobj_t* bleeder);
mobj_t* P_SpawnMissile(mobj_t* source, mobj_t* dest, mobjtype_t type);
// A thing for a missing one: a dummy at 0,0,0, as Chocolate Doom does where
// vanilla read through a null pointer (a target lost to a loaded save).
mobj_t* P_SubstNullMobj(mobj_t* mobj);
// (It may already have exploded: P_CheckMissileSpawn.)
mobj_t* P_SpawnPlayerMissile(mobj_t* source, mobjtype_t type);


//
// P_ENEMY
//
void P_NoiseAlert(mobj_t* target, mobj_t* emmiter);


//
// P_MAPUTL
//
struct divline_t
{
    fixed_t x;
    fixed_t y;
    fixed_t dx;
    fixed_t dy;
};

struct intercept_t
{
    fixed_t frac; // along trace line
    boolean isaline;
    union
    {
        mobj_t* thing;
        line_t* line;
    } d;
};

constexpr auto MAXINTERCEPTS = 128;


using traverser_t = boolean (*)(intercept_t* in);

fixed_t P_AproxDistance(fixed_t dx, fixed_t dy);
int P_PointOnLineSide(fixed_t x, fixed_t y, line_t* line);


int P_BoxOnLineSide(fixed_t* tmbox, line_t* ld);

extern fixed_t opentop;
extern fixed_t openbottom;
extern fixed_t openrange;
extern fixed_t lowfloor;

void P_LineOpening(line_t* linedef);

boolean P_BlockLinesIterator(int x, int y, boolean (*func)(line_t*));
boolean P_BlockThingsIterator(int x, int y, boolean (*func)(mobj_t*));

constexpr auto PT_ADDLINES = 1;
constexpr auto PT_ADDTHINGS = 2;
constexpr auto PT_EARLYOUT = 4;

extern divline_t trace;

boolean P_PathTraverse(fixed_t x1, fixed_t y1, fixed_t x2, fixed_t y2, int flags,
                       boolean (*trav)(intercept_t*));

void P_UnsetThingPosition(mobj_t* thing);
void P_SetThingPosition(mobj_t* thing);


//
// P_MAP
//

// If "floatok" true, move would be ok
// if within "tmfloorz - tmceilingz".
extern boolean floatok;
extern fixed_t tmfloorz;


extern line_t* ceilingline;

// dropoff: moved by its momentum (MBF21 lets scrollers carry things off
// ledges then).
boolean P_TryMove(mobj_t* thing, fixed_t x, fixed_t y, bool dropoff = false);
// MBF: tips a lifeless thing hanging over a ledge off it.
void P_ApplyTorque(mobj_t* mo);
boolean P_TeleportMove(mobj_t* thing, fixed_t x, fixed_t y);
void P_SlideMove(mobj_t* mo);
boolean P_CheckSight(mobj_t* t1, mobj_t* t2);
// The level was loaded: the sight checks pack what they read of it.
void P_InitSight();
// A floor or ceiling moved (or all of them set: a save loaded): the sight
// checks' kept answers no longer hold.
void P_SectorsMoved();
// A line's ends (x1, y1, x2, y2): from the packed copy where the level has
// one (P_InitSight: a pass over many lines reads it instead of the line and
// its vertices), else from its vertices.
void P_LineEnds(int line, fixed_t ends[4]);
// Each node's partition and children (24 bytes: its boxes apart,
// NodeBoxes): what a walk down the tree reads of it. The level's nodes
// (null: none).
using PackedNode = node_t;
const PackedNode* P_PackedNodes();
void P_UseLines(player_t* player);

boolean P_ChangeSector(sector_t* sector, boolean crunch);

extern mobj_t* linetarget; // who got hit (or nullptr)

// skipFlags: things with any of these flags are looked past.
fixed_t P_AimLineAttack(mobj_t* t1, angle_t angle, fixed_t distance, int skipFlags = 0);

void P_LineAttack(mobj_t* t1, angle_t angle, fixed_t distance, fixed_t slope, int damage);

void P_RadiusAttack(mobj_t* spot, mobj_t* source, int damage);
// MBF21's: `damage` at the centre, falling off to nothing at `distance`.
void P_RadiusAttackFull(mobj_t* spot, mobj_t* source, int damage, int distance);


//
// P_SETUP
//
extern byte* rejectmatrix; // for fast sight rejection (null: the map has none)
// (32 bits: big maps' blockmaps are rebuilt past the 16-bit format.)
extern int* blockmaplump; // offsets in blockmap are from here
extern int* blockmap;
extern int bmapwidth;
extern int bmapheight;      // in mapblocks
extern mobj_t** blocklinks; // for thing chains


//
// P_INTER
//

void P_TouchSpecialThing(mobj_t* special, mobj_t* toucher);

void P_DamageMobj(mobj_t* target, mobj_t* inflictor, mobj_t* source, int damage);


//
// P_SPEC
//
// Shared state of the map/sight checks (p_map.cpp, p_sight.cpp).
extern fixed_t attackrange;
extern fixed_t topslope;
extern fixed_t bottomslope;
extern std::vector<line_t*> spechit;
extern line_t* blockline; // the line that last blocked a move, or null
extern int numspechit;


} // namespace engine
