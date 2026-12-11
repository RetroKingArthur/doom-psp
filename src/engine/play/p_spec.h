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
// DESCRIPTION:  none
//	Implements special effects:
//	Texture animation, height or lighting changes
//	 according to adjacent sectors, respective
//	 utility functions, etc.
//
//-----------------------------------------------------------------------------


#pragma once

#include "play/p_rules.h"
#include <vector>

namespace engine {

//
// Boom maps (P_Rules().boom) are played by Boom's rules (as Boom 2.02 and
// PrBoom+'s complevel 9 do): their line specials past the original games'
// and generalized ones, sector types with flag bits, and a sector's floor
// and ceiling able to move at once. Other maps keep the original rules
// exactly (demos and the sync logs depend on it).
//

// Boom's sector type bits; the low five are the original types.
constexpr int DAMAGE_MASK = 0x60;
constexpr int DAMAGE_SHIFT = 5;
constexpr int SECRET_MASK = 0x80;
constexpr int FRICTION_MASK = 0x100;
constexpr int PUSH_MASK = 0x200;
// MBF21's: the damage bits mean instant death (with MBF21's rules), and
// monsters on the floor die.
constexpr int DEATH_MASK = 0x1000;
constexpr int KILL_MONSTERS_MASK = 0x2000;

// The thinker moving a sector's floor, and its ceiling: one and the same
// on original maps (one mover per sector), separate on Boom maps.
inline void*& P_FloorData(sector_t* sec)
{
    return sec->specialdata;
}
inline void*& P_CeilingData(sector_t* sec)
{
    return P_Rules().boom ? sec->ceilingdata : sec->specialdata;
}

//
// End-level timer (-TIMER option)
//


//      Define values for map objects
constexpr auto MO_TELEPORTMAN = 14;


// at game start
void P_InitPicAnims();

// Level precaching: marks, in `present` (indexed by flat or texture
// number), every pic that animates together with a marked one, and for
// textures the other half of each switch, so that none is first loaded
// from disk in the middle of play.
void P_MarkAnimatedFlats(std::vector<char>& present);
void P_MarkAnimatedTextures(std::vector<char>& present);

// at map load
void P_SpawnSpecials();

// every tic
void P_UpdateSpecials();

// when needed
boolean P_UseSpecialLine(mobj_t* thing, line_t* line, int side);

void P_ShootSpecialLine(mobj_t* thing, line_t* line);

void P_CrossSpecialLine(int linenum, int side, mobj_t* thing);
// The same for a line that may not be the map's (MBF's A_LineEffect).
void P_CrossSpecialLinePtr(line_t* line, int side, mobj_t* thing);

// A UMAPINFO boss action: `special` with `tag`, as if on a copy of the
// map's first line, activated by the dying boss with no monster limits.
void P_BossLineAction(mobj_t* boss, int special, int tag);

namespace spec_internal {
// Set while P_BossLineAction runs: line actions accept any special.
extern bool bossAction;
} // namespace spec_internal

void P_PlayerInSpecialSector(player_t* player);

int twoSided(int sector, int line);

sector_t* getSector(int currentSector, int line, int side);

side_t* getSide(int currentSector, int line, int side);

fixed_t P_FindLowestFloorSurrounding(sector_t* sec);
fixed_t P_FindHighestFloorSurrounding(sector_t* sec);

fixed_t P_FindNextHighestFloor(sector_t* sec, int currentheight);

fixed_t P_FindLowestCeilingSurrounding(sector_t* sec);
fixed_t P_FindHighestCeilingSurrounding(sector_t* sec);

int P_FindSectorFromLineTag(line_t* line, int start);

int P_FindMinSurroundingLight(sector_t* sector, int max);

sector_t* getNextSector(line_t* line, sector_t* sec);

// Boom's: the nearest floor/ceiling below or above `currentheight`
// around the sector (or it), the shortest lower/upper texture around it,
// and the sector across its two-sided lines whose floor/ceiling is at a
// height (null if none).
fixed_t P_FindNextLowestFloor(sector_t* sec, int currentheight);
fixed_t P_FindNextLowestCeiling(sector_t* sec, int currentheight);
fixed_t P_FindNextHighestCeiling(sector_t* sec, int currentheight);
fixed_t P_FindShortestTextureAround(int secnum);
fixed_t P_FindShortestUpperAround(int secnum);
sector_t* P_FindModelFloorSector(fixed_t floordestheight, int secnum);
sector_t* P_FindModelCeilingSector(fixed_t ceildestheight, int secnum);

// The next line with the line's tag after line number `start` (-1: the
// first), or -1.
int P_FindLineFromLineTag(const line_t* line, int start);


//
// SPECIAL
//
int EV_DoDonut(line_t* line);


//
// P_LIGHTS
//
struct fireflicker_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::FireFlicker;
    thinker_t thinker;
    sector_t* sector;
    int count;
    int maxlight;
    int minlight;
};


struct lightflash_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::LightFlash;
    thinker_t thinker;
    sector_t* sector;
    int count;
    int maxlight;
    int minlight;
    int maxtime;
    int mintime;
};


struct strobe_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Strobe;
    thinker_t thinker;
    sector_t* sector;
    int count;
    int minlight;
    int maxlight;
    int darktime;
    int brighttime;
};


struct glow_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Glow;
    thinker_t thinker;
    sector_t* sector;
    int minlight;
    int maxlight;
    int direction;
};


constexpr auto GLOWSPEED = 8;
constexpr auto STROBEBRIGHT = 5;
constexpr auto FASTDARK = 15;
constexpr auto SLOWDARK = 35;

void P_SpawnFireFlicker(sector_t* sector);
void T_LightFlash(lightflash_t* flash);

void T_FireFlicker(fireflicker_t* flick);
void P_SpawnLightFlash(sector_t* sector);
void T_StrobeFlash(strobe_t* flash);

void P_SpawnStrobeFlash(sector_t* sector, int fastOrSlow, int inSync);

void EV_StartLightStrobing(line_t* line);
void EV_TurnTagLightsOff(line_t* line);

void EV_LightTurnOn(line_t* line, int bright);

void T_Glow(glow_t* g);
void P_SpawnGlowingLight(sector_t* sector);


//
// P_SWITCH
//
struct switchlist_t
{
    char name1[9];
    char name2[9];
    short episode;
};


enum bwhere_e
{
    top,
    middle,
    bottom
};


struct button_t
{
    line_t* line;
    bwhere_e where;
    int btexture;
    int btimer;
    degenmobj_t* soundorg;
};


// max # of wall switches in a level
constexpr auto MAXSWITCHES = 50;

// 4 players, 4 buttons each at once, max.
constexpr auto MAXBUTTONS = 16;

// 1 second, in ticks.
constexpr auto BUTTONTIME = 35;

extern button_t buttonlist[MAXBUTTONS];

void P_ChangeSwitchTexture(line_t* line, int useAgain);

void P_InitSwitchList();
// Marks the other texture of each switch whose texture is marked.
void P_MarkSwitchTextures(std::vector<char>& present);


//
// P_PLATS
//
enum plat_e
{
    up,
    down,
    waiting,
    in_stasis
};


enum plattype_e
{
    perpetualRaise,
    downWaitUpStay,
    raiseAndChange,
    raiseToNearestAndChange,
    blazeDWUS,
    // Boom's
    genLift,
    genPerpetual,
    toggleUpDn
};


struct plat_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Plat;
    thinker_t thinker;
    sector_t* sector;
    fixed_t speed;
    fixed_t low;
    fixed_t high;
    int wait;
    int count;
    plat_e status;
    plat_e oldstatus;
    boolean crush;
    int tag;
    plattype_e type;
};


constexpr auto PLATWAIT = 3;
constexpr auto PLATSPEED = FRACUNIT;
constexpr auto MAXPLATS = 30; // the original games' limit; Boom maps have none


// The lifts that can be stopped and restarted (null: a free slot).
extern std::vector<plat_t*> activeplats;

void T_PlatRaise(plat_t* plat);

int EV_DoPlat(line_t* line, plattype_e type, int amount);

void P_AddActivePlat(plat_t* plat);
void P_ActivateInStasis(int tag);

void EV_StopPlat(line_t* line);


//
// P_DOORS
//
enum vldoor_e
{
    normal,
    close30ThenOpen,
    close,
    open,
    raiseIn5Mins,
    blazeRaise,
    blazeOpen,
    blazeClose,
    // Boom's generalized doors
    genRaise,
    genBlazeRaise,
    genOpen,
    genBlazeOpen,
    genClose,
    genBlazeClose,
    genCdO,
    genBlazeCdO
};


struct vldoor_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Door;
    thinker_t thinker;
    vldoor_e type;
    sector_t* sector;
    fixed_t topheight;
    fixed_t speed;

    // 1 = up, 0 = waiting at top, -1 = down
    int direction;

    // tics to wait at the top
    int topwait;
    // (keep in case a door going down is reset)
    // when it reaches 0, start going down
    int topcountdown;

    // Boom: a manual door's line; with a tag, the tagged sectors' lights
    // go on as it opens and off as it closes.
    line_t* line;
    int lighttag;
};


constexpr auto VDOORSPEED = FRACUNIT * 2;
constexpr auto VDOORWAIT = 150;

void EV_VerticalDoor(line_t* line, mobj_t* thing);

int EV_DoDoor(line_t* line, vldoor_e type);

int EV_DoLockedDoor(line_t* line, vldoor_e type, mobj_t* thing);

// Boom: whether the player has the keys a generalized locked door asks
// for (if not, says so).
bool P_CanUnlockGenDoor(line_t* line, player_t* player);

void T_VerticalDoor(vldoor_t* door);
void P_SpawnDoorCloseIn30(sector_t* sec);

void P_SpawnDoorRaiseIn5Mins(sector_t* sec, int secnum);


//
// P_CEILNG
//
enum ceiling_e
{
    lowerToFloor,
    raiseToHighest,
    lowerAndCrush,
    crushAndRaise,
    fastCrushAndRaise,
    silentCrushAndRaise,
    // Boom's
    lowerToLowest,
    lowerToMaxFloor,
    genCeiling,
    genCeilingChg,
    genCeilingChg0,
    genCeilingChgT,
    genCrusher,
    genSilentCrusher
};


struct ceiling_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Ceiling;
    thinker_t thinker;
    ceiling_e type;
    sector_t* sector;
    fixed_t bottomheight;
    fixed_t topheight;
    fixed_t speed;
    boolean crush;

    // 1 = up, 0 = waiting, -1 = down
    int direction;

    // ID
    int tag;
    int olddirection;

    // Boom: the ceiling picture and sector type it changes to, and a
    // generalized crusher's speed.
    int newspecial;
    short texture;
    fixed_t oldspeed;
};


constexpr auto CEILSPEED = FRACUNIT;
constexpr auto CEILWAIT = 150;
constexpr auto MAXCEILINGS = 30; // the original games' limit; Boom maps have none

// The ceilings that can be stopped and restarted (null: a free slot).
extern std::vector<ceiling_t*> activeceilings;

int EV_DoCeiling(line_t* line, ceiling_e type);

void T_MoveCeiling(ceiling_t* ceiling);
void P_AddActiveCeiling(ceiling_t* c);

int EV_CeilingCrushStop(line_t* line);
int P_ActivateInStasisCeiling(line_t* line);


//
// P_FLOOR
//
enum floor_e
{
    // lower floor to highest surrounding floor
    lowerFloor,

    // lower floor to lowest surrounding floor
    lowerFloorToLowest,

    // lower floor to highest surrounding floor VERY FAST
    turboLower,

    // raise floor to lowest surrounding CEILING
    raiseFloor,

    // raise floor to next highest surrounding floor
    raiseFloorToNearest,

    // raise floor to shortest height texture around it
    raiseToTexture,

    // lower floor to lowest surrounding floor
    //  and change floorpic
    lowerAndChange,

    raiseFloor24,
    raiseFloor24AndChange,
    raiseFloorCrush,

    // raise to next highest floor, turbo-speed
    raiseFloorTurbo,
    donutRaise,
    raiseFloor512,
    // Boom's
    lowerFloorToNearest,
    genFloor,
    genFloorChg0,
    genFloorChgT,
    genFloorChg,
    buildStair,
    genBuildStair
};

// Boom's floor texture and type changes without moving.
enum change_e
{
    trigChangeOnly,
    numChangeOnly
};

// Boom's elevators: floor and ceiling together.
enum elevator_e
{
    elevateUp,
    elevateDown,
    elevateCurrent
};


enum stair_e
{
    build8, // slowly build by 8
    turbo16 // quickly build by 16
};


struct floormove_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Floor;
    thinker_t thinker;
    floor_e type;
    // As T_MovePlane's: 1 crushes; another non-zero value hurts what is in
    // the way without stopping for it (the original games' stairs, below).
    int crush;
    sector_t* sector;
    int direction;
    int newspecial;
    short texture;
    fixed_t floordestheight;
    fixed_t speed;
};


struct elevator_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Elevator;
    thinker_t thinker;
    elevator_e type;
    sector_t* sector;
    int direction;
    fixed_t floordestheight;
    fixed_t ceilingdestheight;
    fixed_t speed;
};

constexpr auto FLOORSPEED = FRACUNIT;
constexpr auto ELEVATORSPEED = FRACUNIT * 4;

enum result_e
{
    ok,
    crushed,
    pastdest
};

// `crush`: 1 crushes what is in the way; any other non-zero value hurts it
// but stops (the original games' stairs; see EV_BuildStairs).
result_e T_MovePlane(sector_t* sector, fixed_t speed, fixed_t dest, int crush, int floorOrCeiling,
                     int direction);

int EV_BuildStairs(line_t* line, stair_e type);

int EV_DoFloor(line_t* line, floor_e floortype);

void T_MoveFloor(floormove_t* floor);

int EV_DoChange(line_t* line, change_e changetype);
int EV_DoElevator(line_t* line, elevator_e type);
void T_MoveElevator(elevator_t* elevator);

//
// P_TELEPT
//
int EV_Teleport(line_t* line, int side, mobj_t* thing);

// Boom's: to the tagged sector's teleport destination keeping the
// thing's angle and speed relative to it, and through to the line with
// the same tag (reversed: as seen from its other side); no fog or sound.
int EV_SilentTeleport(line_t* line, int side, mobj_t* thing);
int EV_SilentLineTeleport(line_t* line, int side, mobj_t* thing, bool reverse);

} // namespace engine
