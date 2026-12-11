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
// DESCRIPTION:  Ceiling aninmation (lowering, crushing, raising)
//
//-----------------------------------------------------------------------------

#include "core/z_zone.h"
#include "core/per_game.h"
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

static void P_RemoveActiveCeiling(ceiling_t* c);

//
// CEILINGS
//


std::vector<ceiling_t*> activeceilings;


//
// T_MoveCeiling
//

void T_MoveCeiling(ceiling_t* ceiling)
{
    result_e res;

    switch (ceiling->direction) {
    case 0:
        // IN STASIS
        break;
    case 1:
        // UP
        res = T_MovePlane(ceiling->sector, ceiling->speed, ceiling->topheight, false, 1,
                          ceiling->direction);

        if (!(P_LevelState().leveltime & 7)) {
            switch (ceiling->type) {
            case silentCrushAndRaise:
            case genSilentCrusher:
                break;
            default:
                S_StartSound(&ceiling->sector->soundorg, sfx_stnmov);
                // ?
                break;
            }
        }

        if (res == pastdest) {
            switch (ceiling->type) {
            case raiseToHighest:
            case genCeiling:
                P_RemoveActiveCeiling(ceiling);
                break;

            case genCeilingChgT:
            case genCeilingChg0:
                ceiling->sector->special = static_cast<short>(ceiling->newspecial);
                [[fallthrough]];
            case genCeilingChg:
                ceiling->sector->ceilingpic = ceiling->texture;
                P_RemoveActiveCeiling(ceiling);
                break;

            case silentCrushAndRaise:
                S_StartSound(&ceiling->sector->soundorg, sfx_pstop);
                [[fallthrough]];
            case genSilentCrusher:
            case genCrusher:
            case fastCrushAndRaise:
            case crushAndRaise:
                ceiling->direction = -1;
                break;

            default:
                break;
            }
        }
        break;

    case -1:
        // DOWN
        res = T_MovePlane(ceiling->sector, ceiling->speed, ceiling->bottomheight, ceiling->crush, 1,
                          ceiling->direction);

        if (!(P_LevelState().leveltime & 7)) {
            switch (ceiling->type) {
            case silentCrushAndRaise:
            case genSilentCrusher:
                break;
            default:
                S_StartSound(&ceiling->sector->soundorg, sfx_stnmov);
            }
        }

        if (res == pastdest) {
            switch (ceiling->type) {
            case genSilentCrusher:
            case genCrusher:
                if (ceiling->oldspeed < CEILSPEED * 3)
                    ceiling->speed = ceiling->oldspeed;
                ceiling->direction = 1;
                break;

            case silentCrushAndRaise:
                S_StartSound(&ceiling->sector->soundorg, sfx_pstop);
                [[fallthrough]];
            case crushAndRaise:
                ceiling->speed = CEILSPEED;
                [[fallthrough]];
            case fastCrushAndRaise:
                ceiling->direction = 1;
                break;

            case genCeilingChgT:
            case genCeilingChg0:
                ceiling->sector->special = static_cast<short>(ceiling->newspecial);
                [[fallthrough]];
            case genCeilingChg:
                ceiling->sector->ceilingpic = ceiling->texture;
                P_RemoveActiveCeiling(ceiling);
                break;

            case lowerAndCrush:
            case lowerToFloor:
            case lowerToLowest:
            case lowerToMaxFloor:
            case genCeiling:
                P_RemoveActiveCeiling(ceiling);
                break;

            default:
                break;
            }
        } else // ( res != pastdest )
        {
            if (res == crushed) {
                switch (ceiling->type) {
                case genCrusher:
                case genSilentCrusher:
                    if (ceiling->oldspeed < CEILSPEED * 3)
                        ceiling->speed = CEILSPEED / 8;
                    break;
                case silentCrushAndRaise:
                case crushAndRaise:
                case lowerAndCrush:
                    ceiling->speed = CEILSPEED / 8;
                    break;

                default:
                    break;
                }
            }
        }
        break;
    }
}


//
// EV_DoCeiling
// Move a ceiling up/down and all around!
//
int EV_DoCeiling(line_t* line, ceiling_e type)
{
    int secnum;
    int rtn;
    sector_t* sec;
    ceiling_t* ceiling;

    secnum = -1;
    rtn = 0;

    //	Reactivate in-stasis ceilings...for certain types.
    switch (type) {
    case fastCrushAndRaise:
    case silentCrushAndRaise:
    case crushAndRaise:
        // Boom counts a restarted crusher as done (a W1 line is used up).
        if (P_ActivateInStasisCeiling(line) && P_Rules().boom)
            rtn = 1;
    default:
        break;
    }

    while ((secnum = P_FindSectorFromLineTag(line, secnum)) >= 0) {
        sec = &P_Level().sectors[secnum];
        if (P_CeilingData(sec))
            continue;

        // new door thinker
        rtn = 1;
        ceiling = Z_New<ceiling_t>(PU_LEVSPEC);
        P_AddThinker(&ceiling->thinker);
        P_CeilingData(sec) = ceiling;
        ceiling->thinker.start<ceiling_t>();
        ceiling->sector = sec;
        ceiling->crush = false;
        ceiling->newspecial = 0;
        ceiling->texture = 0;
        ceiling->oldspeed = 0;

        switch (type) {
        case fastCrushAndRaise:
            ceiling->crush = true;
            ceiling->topheight = sec->ceilingheight;
            ceiling->bottomheight = sec->floorheight + (8 * FRACUNIT);
            ceiling->direction = -1;
            ceiling->speed = CEILSPEED * 2;
            break;

        case silentCrushAndRaise:
        case crushAndRaise:
            ceiling->crush = true;
            ceiling->topheight = sec->ceilingheight;
        case lowerAndCrush:
        case lowerToFloor:
            ceiling->bottomheight = sec->floorheight;
            if (type != lowerToFloor)
                ceiling->bottomheight += 8 * FRACUNIT;
            ceiling->direction = -1;
            ceiling->speed = CEILSPEED;
            break;

        case raiseToHighest:
            ceiling->topheight = P_FindHighestCeilingSurrounding(sec);
            ceiling->direction = 1;
            ceiling->speed = CEILSPEED;
            break;

        case lowerToLowest:
            ceiling->bottomheight = P_FindLowestCeilingSurrounding(sec);
            ceiling->direction = -1;
            ceiling->speed = CEILSPEED;
            break;

        case lowerToMaxFloor:
            ceiling->bottomheight = P_FindHighestFloorSurrounding(sec);
            ceiling->direction = -1;
            ceiling->speed = CEILSPEED;
            break;

        default:
            break;
        }

        ceiling->tag = sec->tag;
        ceiling->type = type;
        P_AddActiveCeiling(ceiling);
    }
    return rtn;
}


//
// Add an active ceiling
//
void P_AddActiveCeiling(ceiling_t* c)
{
    for (ceiling_t*& slot : activeceilings) {
        if (slot == nullptr) {
            slot = c;
            return;
        }
    }
    // The original games forget a ceiling past their 30th: it can no
    // longer be stopped or restarted, and never ends.
    if (P_Rules().boom || activeceilings.size() < MAXCEILINGS)
        activeceilings.push_back(c);
}


//
// Remove a ceiling's thinker
//
static void P_RemoveActiveCeiling(ceiling_t* c)
{
    for (ceiling_t*& slot : activeceilings) {
        if (slot == c) {
            P_CeilingData(slot->sector) = nullptr;
            P_RemoveThinker(&slot->thinker);
            slot = nullptr;
            break;
        }
    }
}


//
// Restart a ceiling that's in-stasis
//
int P_ActivateInStasisCeiling(line_t* line)
{
    int rtn = 0;
    for (ceiling_t* c : activeceilings) {
        if (c && (c->tag == line->tag) && (c->direction == 0)) {
            c->direction = c->olddirection;
            c->thinker.start<ceiling_t>();
            rtn = 1;
        }
    }
    return rtn;
}


//
// EV_CeilingCrushStop
// Stop a ceiling from crushing!
//
int EV_CeilingCrushStop(line_t* line)
{
    int rtn = 0;
    for (ceiling_t* c : activeceilings) {
        if (c && (c->tag == line->tag) && (c->direction != 0)) {
            c->olddirection = c->direction;
            c->thinker.stopThinking();
            c->direction = 0; // in-stasis
            rtn = 1;
        }
    }
    return rtn;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(activeceilings);

} // namespace engine
