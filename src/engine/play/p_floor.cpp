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
//	Floor animation: raising stairs.
//
//-----------------------------------------------------------------------------

#include "core/z_zone.h"
#include "core/doomdef.h"
#include "play/p_local.h"

#include "sound/s_sound.h"

// State.
#include "core/doomstat.h"
#include "render/r_state.h"
// Data.
#include "core/sounds.h"
#include "play/p_rules.h"

namespace engine {

//
// FLOORS
//

//
// Move a plane (floor or ceiling) and check for crushing
//
// Boom's rules (P_Rules().boom): a floor going down is never stopped by
// what it carries, a floor going up stops at the ceiling and a ceiling
// going down at the floor, and a crushing floor stops at what it crushes.
//
result_e T_MovePlane(sector_t* sector, fixed_t speed, fixed_t dest, int crush, int floorOrCeiling,
                     int direction)
{
    boolean flag;
    fixed_t lastpos;
    const bool boom = P_Rules().boom;
    // (Its heights changed, however it returns: the sight checks told.)
    struct Moved
    {
        sector_t* sector;
        fixed_t floor = sector->floorheight, ceiling = sector->ceilingheight;
        ~Moved()
        {
            if (sector->floorheight != floor || sector->ceilingheight != ceiling)
                P_SectorsMoved();
        }
    } const moved{sector};

    switch (floorOrCeiling) {
    case 0:
        // FLOOR
        switch (direction) {
        case -1:
            // DOWN
            if (sector->floorheight - speed < dest) {
                lastpos = sector->floorheight;
                sector->floorheight = dest;
                flag = P_ChangeSector(sector, crush);
                if (flag == true) {
                    sector->floorheight = lastpos;
                    P_ChangeSector(sector, crush);
                    //return crushed;
                }
                return pastdest;
            } else {
                lastpos = sector->floorheight;
                sector->floorheight -= speed;
                flag = P_ChangeSector(sector, crush);
                if (flag == true && !boom) {
                    sector->floorheight = lastpos;
                    P_ChangeSector(sector, crush);
                    return crushed;
                }
            }
            break;

        case 1:
            // UP
            if (boom && dest > sector->ceilingheight)
                dest = sector->ceilingheight;
            if (sector->floorheight + speed > dest) {
                lastpos = sector->floorheight;
                sector->floorheight = dest;
                flag = P_ChangeSector(sector, crush);
                if (flag == true) {
                    sector->floorheight = lastpos;
                    P_ChangeSector(sector, crush);
                    //return crushed;
                }
                return pastdest;
            } else {
                // COULD GET CRUSHED
                lastpos = sector->floorheight;
                sector->floorheight += speed;
                flag = P_ChangeSector(sector, crush);
                if (flag == true) {
                    if (crush == true && !boom)
                        return crushed;
                    sector->floorheight = lastpos;
                    P_ChangeSector(sector, crush);
                    return crushed;
                }
            }
            break;
        }
        break;

    case 1:
        // CEILING
        switch (direction) {
        case -1:
            // DOWN
            if (boom && dest < sector->floorheight)
                dest = sector->floorheight;
            if (sector->ceilingheight - speed < dest) {
                lastpos = sector->ceilingheight;
                sector->ceilingheight = dest;
                flag = P_ChangeSector(sector, crush);

                if (flag == true) {
                    sector->ceilingheight = lastpos;
                    P_ChangeSector(sector, crush);
                    //return crushed;
                }
                return pastdest;
            } else {
                // COULD GET CRUSHED
                lastpos = sector->ceilingheight;
                sector->ceilingheight -= speed;
                flag = P_ChangeSector(sector, crush);

                if (flag == true) {
                    if (crush == true)
                        return crushed;
                    sector->ceilingheight = lastpos;
                    P_ChangeSector(sector, crush);
                    return crushed;
                }
            }
            break;

        case 1:
            // UP
            if (sector->ceilingheight + speed > dest) {
                lastpos = sector->ceilingheight;
                sector->ceilingheight = dest;
                flag = P_ChangeSector(sector, crush);
                if (flag == true) {
                    sector->ceilingheight = lastpos;
                    P_ChangeSector(sector, crush);
                    //return crushed;
                }
                return pastdest;
            } else {
                lastpos = sector->ceilingheight;
                sector->ceilingheight += speed;
                flag = P_ChangeSector(sector, crush);
                // UNUSED
            }
            break;
        }
        break;
    }
    return ok;
}


namespace {

// Boom's generalized stairs: a step that has arrived frees its staircase
// for building again once every step of it has.
void unlockStairs(sector_t* sector)
{
    const LevelArray<sector_t>& sectors = P_Level().sectors;
    if (sector->stairlock != -2)
        return;
    sector_t* sec = sector;
    sec->stairlock = -1;
    while (sec->prevsec != -1 && sectors[sec->prevsec].stairlock != -2)
        sec = &sectors[sec->prevsec];
    if (sec->prevsec != -1)
        return;
    sec = sector;
    while (sec->nextsec != -1 && sectors[sec->nextsec].stairlock != -2)
        sec = &sectors[sec->nextsec];
    if (sec->nextsec != -1)
        return;
    while (sec->prevsec != -1) {
        sec->stairlock = 0;
        sec = &sectors[sec->prevsec];
    }
    sec->stairlock = 0;
}

// A new floor mover for `sec` (fields Boom reads cleared).
floormove_t* newFloor(sector_t* sec)
{
    auto* floor = Z_New<floormove_t>(PU_LEVSPEC);
    P_AddThinker(&floor->thinker);
    P_FloorData(sec) = floor;
    floor->thinker.start<floormove_t>();
    floor->sector = sec;
    floor->crush = false;
    floor->newspecial = 0;
    floor->texture = 0;
    return floor;
}

} // namespace


//
// MOVE A FLOOR TO IT'S DESTINATION (UP OR DOWN)
//
void T_MoveFloor(floormove_t* floor)
{
    result_e res;

    res = T_MovePlane(floor->sector, floor->speed, floor->floordestheight, floor->crush, 0,
                      floor->direction);

    if (!(P_LevelState().leveltime & 7))
        S_StartSound(&floor->sector->soundorg, sfx_stnmov);

    if (res == pastdest) {
        P_FloorData(floor->sector) = nullptr;

        if (floor->direction == 1) {
            switch (floor->type) {
            case donutRaise:
                floor->sector->special = floor->newspecial;
                floor->sector->floorpic = floor->texture;
                break;
            case genFloorChgT:
            case genFloorChg0:
                floor->sector->special = floor->newspecial;
                [[fallthrough]];
            case genFloorChg:
                floor->sector->floorpic = floor->texture;
                break;
            default:
                break;
            }
        } else if (floor->direction == -1) {
            switch (floor->type) {
            case lowerAndChange:
                floor->sector->special = floor->newspecial;
                floor->sector->floorpic = floor->texture;
                break;
            case genFloorChgT:
            case genFloorChg0:
                floor->sector->special = floor->newspecial;
                [[fallthrough]];
            case genFloorChg:
                floor->sector->floorpic = floor->texture;
                break;
            default:
                break;
            }
        }
        P_RemoveThinker(&floor->thinker);
        if (P_Rules().boom)
            unlockStairs(floor->sector);

        S_StartSound(&floor->sector->soundorg, sfx_pstop);
    }
}


//
// Boom's elevators: floor and ceiling move together, the one in front
// first so that the sector never closes.
//
void T_MoveElevator(elevator_t* elevator)
{
    result_e res;

    if (elevator->direction < 0) {
        res = T_MovePlane(elevator->sector, elevator->speed, elevator->ceilingdestheight, false, 1,
                          elevator->direction);
        if (res == ok || res == pastdest)
            T_MovePlane(elevator->sector, elevator->speed, elevator->floordestheight, false, 0,
                        elevator->direction);
    } else {
        res = T_MovePlane(elevator->sector, elevator->speed, elevator->floordestheight, false, 0,
                          elevator->direction);
        if (res == ok || res == pastdest)
            T_MovePlane(elevator->sector, elevator->speed, elevator->ceilingdestheight, false, 1,
                        elevator->direction);
    }

    if (!(P_LevelState().leveltime & 7))
        S_StartSound(&elevator->sector->soundorg, sfx_stnmov);

    if (res == pastdest) {
        P_FloorData(elevator->sector) = nullptr;
        P_CeilingData(elevator->sector) = nullptr;
        P_RemoveThinker(&elevator->thinker);
        S_StartSound(&elevator->sector->soundorg, sfx_pstop);
    }
}


//
// HANDLE FLOOR TYPES
//
int EV_DoFloor(line_t* line, floor_e floortype)
{
    int secnum;
    int rtn;
    int i;
    sector_t* sec;
    floormove_t* floor;
    const bool boom = P_Rules().boom;

    secnum = -1;
    rtn = 0;
    while ((secnum = P_FindSectorFromLineTag(line, secnum)) >= 0) {
        sec = &P_Level().sectors[secnum];

        // ALREADY MOVING?  IF SO, KEEP GOING...
        if (P_FloorData(sec))
            continue;

        // new floor thinker
        rtn = 1;
        floor = Z_New<floormove_t>(PU_LEVSPEC);
        P_AddThinker(&floor->thinker);
        P_FloorData(sec) = floor;
        floor->thinker.start<floormove_t>();
        floor->type = floortype;
        floor->crush = false;

        switch (floortype) {
        case lowerFloor:
            floor->direction = -1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = P_FindHighestFloorSurrounding(sec);
            break;

        case lowerFloorToLowest:
            floor->direction = -1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = P_FindLowestFloorSurrounding(sec);
            break;

        case lowerFloorToNearest:
            floor->direction = -1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = P_FindNextLowestFloor(sec, floor->sector->floorheight);
            break;

        case turboLower:
            floor->direction = -1;
            floor->sector = sec;
            floor->speed = FLOORSPEED * 4;
            floor->floordestheight = P_FindHighestFloorSurrounding(sec);
            if (floor->floordestheight != sec->floorheight)
                floor->floordestheight += 8 * FRACUNIT;
            break;

        case raiseFloorCrush:
            floor->crush = true;
        case raiseFloor:
            floor->direction = 1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = P_FindLowestCeilingSurrounding(sec);
            if (floor->floordestheight > sec->ceilingheight)
                floor->floordestheight = sec->ceilingheight;
            floor->floordestheight -= (8 * FRACUNIT) * (floortype == raiseFloorCrush);
            break;

        case raiseFloorTurbo:
            floor->direction = 1;
            floor->sector = sec;
            floor->speed = FLOORSPEED * 4;
            floor->floordestheight = P_FindNextHighestFloor(sec, sec->floorheight);
            break;

        case raiseFloorToNearest:
            floor->direction = 1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = P_FindNextHighestFloor(sec, sec->floorheight);
            break;

        case raiseFloor24:
            floor->direction = 1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = floor->sector->floorheight + 24 * FRACUNIT;
            break;
        case raiseFloor512:
            floor->direction = 1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = floor->sector->floorheight + 512 * FRACUNIT;
            break;

        case raiseFloor24AndChange:
            floor->direction = 1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = floor->sector->floorheight + 24 * FRACUNIT;
            sec->floorpic = line->frontsector->floorpic;
            sec->special = line->frontsector->special;
            break;

        case raiseToTexture: {
            int minsize = MAXINT;
            side_t* side;

            floor->direction = 1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            if (boom) {
                // Boom: missing textures are not counted (the original
                // games take the first texture's height for them).
                floor->floordestheight = (floor->sector->floorheight >> FRACBITS) +
                                         (P_FindShortestTextureAround(secnum) >> FRACBITS);
                if (floor->floordestheight > 32000)
                    floor->floordestheight = 32000;
                floor->floordestheight <<= FRACBITS;
                break;
            }
            for (i = 0; i < sec->linecount; i++) {
                if (twoSided(secnum, i)) {
                    side = getSide(secnum, i, 0);
                    if (side->bottomtexture >= 0)
                        if (R_Data().textureheight[side->bottomtexture] < minsize)
                            minsize = R_Data().textureheight[side->bottomtexture];
                    side = getSide(secnum, i, 1);
                    if (side->bottomtexture >= 0)
                        if (R_Data().textureheight[side->bottomtexture] < minsize)
                            minsize = R_Data().textureheight[side->bottomtexture];
                }
            }
            floor->floordestheight = floor->sector->floorheight + minsize;
        } break;

        case lowerAndChange:
            floor->direction = -1;
            floor->sector = sec;
            floor->speed = FLOORSPEED;
            floor->floordestheight = P_FindLowestFloorSurrounding(sec);
            floor->texture = sec->floorpic;
            if (boom) {
                // Boom: keeps the sector's type unless a model is found.
                floor->newspecial = sec->special;
                if (sector_t* model = P_FindModelFloorSector(floor->floordestheight, secnum)) {
                    floor->texture = model->floorpic;
                    floor->newspecial = model->special;
                }
                break;
            }

            for (i = 0; i < sec->linecount; i++) {
                if (twoSided(secnum, i)) {
                    if (getSide(secnum, i, 0)->sector - P_Level().sectors == secnum) {
                        sec = getSector(secnum, i, 1);

                        if (sec->floorheight == floor->floordestheight) {
                            floor->texture = sec->floorpic;
                            floor->newspecial = sec->special;
                            break;
                        }
                    } else {
                        sec = getSector(secnum, i, 0);

                        if (sec->floorheight == floor->floordestheight) {
                            floor->texture = sec->floorpic;
                            floor->newspecial = sec->special;
                            break;
                        }
                    }
                }
            }
        default:
            break;
        }
    }
    return rtn;
}


//
// Boom: change a floor's texture and type without moving it, to the
// line's front sector's or (numeric) a neighbour's at the same height.
//
int EV_DoChange(line_t* line, change_e changetype)
{
    int rtn = 0;
    for (int secnum = -1; (secnum = P_FindSectorFromLineTag(line, secnum)) >= 0;) {
        sector_t* sec = &P_Level().sectors[secnum];
        rtn = 1;
        switch (changetype) {
        case trigChangeOnly:
            sec->floorpic = line->frontsector->floorpic;
            sec->special = line->frontsector->special;
            break;
        case numChangeOnly:
            if (sector_t* model = P_FindModelFloorSector(sec->floorheight, secnum)) {
                sec->floorpic = model->floorpic;
                sec->special = model->special;
            }
            break;
        }
    }
    return rtn;
}


//
// BUILD A STAIRCASE!
//
// The original games leave a step's type and crush unset: whatever the
// memory held. As PrBoom+ does, a step's type is its own (no texture or
// type change when it arrives) and its crush hurts what is in the way
// but does not crush it (as nearly any stale value did).
constexpr int kStairsCrush = 10;

static int buildBoomStairs(line_t* line, stair_e type);

int EV_BuildStairs(line_t* line, stair_e type)
{
    int secnum;
    int height;
    int i;
    int newsecnum;
    int texture;
    int ok;
    int rtn;

    sector_t* sec;
    sector_t* tsec;

    floormove_t* floor;

    fixed_t stairsize;
    fixed_t speed;

    if (P_Rules().boom)
        return buildBoomStairs(line, type);

    secnum = -1;
    rtn = 0;
    while ((secnum = P_FindSectorFromLineTag(line, secnum)) >= 0) {
        sec = &P_Level().sectors[secnum];

        // ALREADY MOVING?  IF SO, KEEP GOING...
        if (sec->specialdata)
            continue;

        // new floor thinker
        rtn = 1;
        floor = Z_New<floormove_t>(PU_LEVSPEC);
        P_AddThinker(&floor->thinker);
        sec->specialdata = floor;
        floor->thinker.start<floormove_t>();
        floor->direction = 1;
        floor->sector = sec;
        floor->type = buildStair;
        floor->crush = kStairsCrush;
        switch (type) {
        case build8:
            speed = FLOORSPEED / 4;
            stairsize = 8 * FRACUNIT;
            break;
        case turbo16:
            speed = FLOORSPEED * 4;
            stairsize = 16 * FRACUNIT;
            break;
        }
        floor->speed = speed;
        height = sec->floorheight + stairsize;
        floor->floordestheight = height;

        texture = sec->floorpic;

        // Find next sector to raise
        // 1.	Find 2-sided line with same sector side[0]
        // 2.	Other side is the next sector to raise
        do {
            ok = 0;
            for (i = 0; i < sec->linecount; i++) {
                if (!((sec->lines[i])->flags & ML_TWOSIDED))
                    continue;

                tsec = (sec->lines[i])->frontsector;
                newsecnum = tsec - P_Level().sectors;

                if (secnum != newsecnum)
                    continue;

                tsec = (sec->lines[i])->backsector;
                newsecnum = tsec - P_Level().sectors;

                if (tsec->floorpic != texture)
                    continue;

                height += stairsize;

                if (tsec->specialdata)
                    continue;

                sec = tsec;
                secnum = newsecnum;
                floor = Z_New<floormove_t>(PU_LEVSPEC);

                P_AddThinker(&floor->thinker);

                sec->specialdata = floor;
                floor->thinker.start<floormove_t>();
                floor->direction = 1;
                floor->sector = sec;
                floor->speed = speed;
                floor->floordestheight = height;
                floor->type = buildStair;
                floor->crush = kStairsCrush;
                ok = 1;
                break;
            }
        } while (ok);
    }
    return rtn;
}

// Boom's: each tagged sector starts its own staircase (the original
// games go on from the last step), a step already moving is skipped
// without leaving a gap, and turbo stairs crush.
static int buildBoomStairs(line_t* line, stair_e type)
{
    int rtn = 0;
    for (int ssec = -1; (ssec = P_FindSectorFromLineTag(line, ssec)) >= 0;) {
        int secnum = ssec;
        sector_t* sec = &P_Level().sectors[secnum];
        if (P_FloorData(sec))
            continue;

        rtn = 1;
        const fixed_t speed = type == build8 ? FLOORSPEED / 4 : FLOORSPEED * 4;
        const fixed_t stairsize = type == build8 ? 8 * FRACUNIT : 16 * FRACUNIT;
        const bool crush = type != build8;

        floormove_t* floor = newFloor(sec);
        floor->direction = 1;
        floor->type = buildStair;
        floor->crush = crush;
        floor->speed = speed;
        fixed_t height = sec->floorheight + stairsize;
        floor->floordestheight = height;
        const short texture = sec->floorpic;

        for (bool ok = true; ok;) {
            ok = false;
            for (int i = 0; i < sec->linecount; i++) {
                line_t* l = sec->lines[i];
                if (!(l->flags & ML_TWOSIDED) || l->frontsector - P_Level().sectors != secnum)
                    continue;
                sector_t* tsec = l->backsector;
                if (!tsec || tsec->floorpic != texture || P_FloorData(tsec))
                    continue;
                height += stairsize;
                sec = tsec;
                secnum = static_cast<int>(tsec - P_Level().sectors);
                floor = newFloor(sec);
                floor->direction = 1;
                floor->type = buildStair;
                floor->crush = crush;
                floor->speed = speed;
                floor->floordestheight = height;
                ok = true;
                break;
            }
        }
    }
    return rtn;
}


//
// Boom: start elevators in the tagged sectors (not already moving).
//
int EV_DoElevator(line_t* line, elevator_e elevtype)
{
    int rtn = 0;
    for (int secnum = -1; (secnum = P_FindSectorFromLineTag(line, secnum)) >= 0;) {
        sector_t* sec = &P_Level().sectors[secnum];
        if (P_FloorData(sec) || P_CeilingData(sec))
            continue;

        rtn = 1;
        auto* elevator = Z_New<elevator_t>(PU_LEVSPEC);
        P_AddThinker(&elevator->thinker);
        P_FloorData(sec) = elevator;
        P_CeilingData(sec) = elevator;
        elevator->thinker.start<elevator_t>();
        elevator->type = elevtype;
        elevator->sector = sec;
        elevator->speed = ELEVATORSPEED;

        switch (elevtype) {
        case elevateDown:
            elevator->direction = -1;
            elevator->floordestheight = P_FindNextLowestFloor(sec, sec->floorheight);
            break;
        case elevateUp:
            elevator->direction = 1;
            elevator->floordestheight = P_FindNextHighestFloor(sec, sec->floorheight);
            break;
        case elevateCurrent:
            elevator->floordestheight = line->frontsector->floorheight;
            elevator->direction = elevator->floordestheight > sec->floorheight ? 1 : -1;
            break;
        }
        elevator->ceilingdestheight =
            elevator->floordestheight + sec->ceilingheight - sec->floorheight;
    }
    return rtn;
}

} // namespace engine
