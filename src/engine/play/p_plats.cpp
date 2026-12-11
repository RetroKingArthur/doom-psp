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
//	Plats (i.e. elevator platforms) code, raising/lowering.
//
//-----------------------------------------------------------------------------

#include "sys/i_system.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "core/m_random.h"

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

static void P_RemoveActivePlat(plat_t* plat);

std::vector<plat_t*> activeplats;


//
// Move a plat up and down
//
void T_PlatRaise(plat_t* plat)
{
    result_e res;

    switch (plat->status) {
    case up:
        res = T_MovePlane(plat->sector, plat->speed, plat->high, plat->crush, 0, 1);

        if (plat->type == raiseAndChange || plat->type == raiseToNearestAndChange) {
            if (!(P_LevelState().leveltime & 7))
                S_StartSound(&plat->sector->soundorg, sfx_stnmov);
        }


        if (res == crushed && (!plat->crush)) {
            plat->count = plat->wait;
            plat->status = down;
            S_StartSound(&plat->sector->soundorg, sfx_pstart);
        } else {
            if (res == pastdest) {
                if (plat->type != toggleUpDn) {
                    plat->count = plat->wait;
                    plat->status = waiting;
                    S_StartSound(&plat->sector->soundorg, sfx_pstop);
                } else {
                    // Boom's toggle: rests until triggered again.
                    plat->oldstatus = plat->status;
                    plat->status = in_stasis;
                }

                switch (plat->type) {
                case blazeDWUS:
                case downWaitUpStay:
                case genLift:
                    P_RemoveActivePlat(plat);
                    break;

                case raiseAndChange:
                case raiseToNearestAndChange:
                    P_RemoveActivePlat(plat);
                    break;

                default:
                    break;
                }
            }
        }
        break;

    case down:
        res = T_MovePlane(plat->sector, plat->speed, plat->low, false, 0, -1);

        if (res == pastdest) {
            if (plat->type != toggleUpDn) {
                plat->count = plat->wait;
                plat->status = waiting;
                S_StartSound(&plat->sector->soundorg, sfx_pstop);
            } else {
                plat->oldstatus = plat->status;
                plat->status = in_stasis;
            }

            // Boom: a raise-and-change lift sent back down by something
            // in its way ends there (the original games leave it waiting
            // forever).
            if (P_Rules().boom) {
                switch (plat->type) {
                case raiseAndChange:
                case raiseToNearestAndChange:
                    P_RemoveActivePlat(plat);
                    break;
                default:
                    break;
                }
            }
        }
        break;

    case waiting:
        if (!--plat->count) {
            if (plat->sector->floorheight == plat->low)
                plat->status = up;
            else
                plat->status = down;
            S_StartSound(&plat->sector->soundorg, sfx_pstart);
        }
    case in_stasis:
        break;
    }
}


//
// Do Platforms
//  "amount" is only used for SOME platforms.
//
int EV_DoPlat(line_t* line, plattype_e type, int amount)
{
    plat_t* plat;
    int secnum;
    int rtn;
    sector_t* sec;

    secnum = -1;
    rtn = 0;


    //	Activate all <type> plats that are in_stasis
    switch (type) {
    case perpetualRaise:
        P_ActivateInStasis(line->tag);
        break;

    case toggleUpDn:
        P_ActivateInStasis(line->tag);
        rtn = 1;
        break;

    default:
        break;
    }

    while ((secnum = P_FindSectorFromLineTag(line, secnum)) >= 0) {
        sec = &P_Level().sectors[secnum];

        if (P_FloorData(sec))
            continue;

        // Find lowest & highest floors around sector
        rtn = 1;
        plat = Z_New<plat_t>(PU_LEVSPEC);
        P_AddThinker(&plat->thinker);

        plat->type = type;
        plat->sector = sec;
        P_FloorData(plat->sector) = plat;
        plat->thinker.start<plat_t>();
        plat->crush = false;
        plat->oldstatus = up; // (unset in the originals, until it stops)
        plat->tag = line->tag;
        if (P_Rules().boom)
            plat->low = sec->floorheight; // as Boom (unset in the originals)

        switch (type) {
        case raiseToNearestAndChange:
            plat->speed = PLATSPEED / 2;
            sec->floorpic = P_Level().sides[line->sidenum[0]].sector->floorpic;
            plat->high = P_FindNextHighestFloor(sec, sec->floorheight);
            plat->wait = 0;
            plat->status = up;
            // NO MORE DAMAGE, IF APPLICABLE
            sec->special = 0;

            S_StartSound(&sec->soundorg, sfx_stnmov);
            break;

        case raiseAndChange:
            plat->speed = PLATSPEED / 2;
            sec->floorpic = P_Level().sides[line->sidenum[0]].sector->floorpic;
            plat->high = sec->floorheight + amount * FRACUNIT;
            plat->wait = 0;
            plat->status = up;

            S_StartSound(&sec->soundorg, sfx_stnmov);
            break;

        case downWaitUpStay:
            plat->speed = PLATSPEED * 4;
            plat->low = P_FindLowestFloorSurrounding(sec);

            if (plat->low > sec->floorheight)
                plat->low = sec->floorheight;

            plat->high = sec->floorheight;
            plat->wait = 35 * PLATWAIT;
            plat->status = down;
            S_StartSound(&sec->soundorg, sfx_pstart);
            break;

        case blazeDWUS:
            plat->speed = PLATSPEED * 8;
            plat->low = P_FindLowestFloorSurrounding(sec);

            if (plat->low > sec->floorheight)
                plat->low = sec->floorheight;

            plat->high = sec->floorheight;
            plat->wait = 35 * PLATWAIT;
            plat->status = down;
            S_StartSound(&sec->soundorg, sfx_pstart);
            break;

        case perpetualRaise:
            plat->speed = PLATSPEED;
            plat->low = P_FindLowestFloorSurrounding(sec);

            if (plat->low > sec->floorheight)
                plat->low = sec->floorheight;

            plat->high = P_FindHighestFloorSurrounding(sec);

            if (plat->high < sec->floorheight)
                plat->high = sec->floorheight;

            plat->wait = 35 * PLATWAIT;
            plat->status = static_cast<plat_e>(P_Random() & 1);

            S_StartSound(&sec->soundorg, sfx_pstart);
            break;

        case toggleUpDn:
            // Boom's instant toggle: the floor goes between the ceiling
            // and where it is, crushing.
            plat->speed = PLATSPEED;
            plat->wait = 35 * PLATWAIT;
            plat->crush = true;
            plat->low = sec->ceilingheight;
            plat->high = sec->floorheight;
            plat->status = down;
            break;

        default:
            break;
        }
        P_AddActivePlat(plat);
    }
    return rtn;
}


void P_ActivateInStasis(int tag)
{
    for (plat_t* plat : activeplats)
        if (plat && plat->tag == tag && plat->status == in_stasis) {
            if (plat->type == toggleUpDn)
                plat->status = plat->oldstatus == up ? down : up;
            else
                plat->status = plat->oldstatus;
            plat->thinker.start<plat_t>();
        }
}

void EV_StopPlat(line_t* line)
{
    for (plat_t* plat : activeplats)
        if (plat && (plat->status != in_stasis) && (plat->tag == line->tag)) {
            plat->oldstatus = plat->status;
            plat->status = in_stasis;
            plat->thinker.stopThinking();
        }
}

void P_AddActivePlat(plat_t* plat)
{
    for (plat_t*& slot : activeplats)
        if (slot == nullptr) {
            slot = plat;
            return;
        }
    if (!P_Rules().boom && activeplats.size() >= MAXPLATS)
        I_Error("P_AddActivePlat: no more plats!");
    activeplats.push_back(plat);
}

static void P_RemoveActivePlat(plat_t* plat)
{
    for (plat_t*& slot : activeplats)
        if (plat == slot) {
            P_FloorData(slot->sector) = nullptr;
            P_RemoveThinker(&slot->thinker);
            slot = nullptr;

            return;
        }
    I_Error("P_RemoveActivePlat: can't find plat!");
}

// A game's, gone with it (core/per_game.h).
PER_GAME(activeplats);

} // namespace engine
