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
// DESCRIPTION: Door animation code (opening/closing)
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
#include "core/dstrings.h"
#include "core/sounds.h"
#include "play/p_rules.h"

namespace engine {

namespace {

// Boom: a manual door with a tag lights the tagged sectors as it opens
// (`level` FRACUNIT) and darkens them as it closes (0): each to between
// its darkest and brightest neighbour.
void lightTurnOnPartway(line_t* line, fixed_t level)
{
    for (int i = -1; (i = P_FindSectorFromLineTag(line, i)) >= 0;) {
        sector_t* sector = &P_Level().sectors[i];
        int bright = 0;
        int min = sector->lightlevel;
        for (int j = 0; j < sector->linecount; j++) {
            if (sector_t* temp = getNextSector(sector->lines[j], sector)) {
                if (temp->lightlevel > bright)
                    bright = temp->lightlevel;
                if (temp->lightlevel < min)
                    min = temp->lightlevel;
            }
        }
        sector->lightlevel =
            static_cast<short>((level * bright + (FRACUNIT - level) * min) >> FRACBITS);
    }
}

// Ends a door: frees its sector's ceiling.
void endDoor(vldoor_t* door)
{
    P_CeilingData(door->sector) = nullptr;
    P_RemoveThinker(&door->thinker); // unlink and free
}

// A new door thinker moving `sec`'s ceiling (Boom's fields cleared).
vldoor_t* newDoor(sector_t* sec)
{
    auto* door = Z_New<vldoor_t>(PU_LEVSPEC);
    P_AddThinker(&door->thinker);
    P_CeilingData(sec) = door;
    door->thinker.start<vldoor_t>();
    door->sector = sec;
    door->line = nullptr;
    door->lighttag = 0;
    return door;
}

} // namespace

//
// VERTICAL DOORS
//

//
// T_VerticalDoor
//
void T_VerticalDoor(vldoor_t* door)
{
    result_e res;

    switch (door->direction) {
    case 0:
        // WAITING
        if (!--door->topcountdown) {
            switch (door->type) {
            case blazeRaise:
            case genBlazeRaise:
                door->direction = -1; // time to go back down
                S_StartSound(&door->sector->soundorg, sfx_bdcls);
                break;

            case normal:
            case genRaise:
                door->direction = -1; // time to go back down
                S_StartSound(&door->sector->soundorg, sfx_dorcls);
                break;

            case close30ThenOpen:
            case genCdO:
                door->direction = 1;
                S_StartSound(&door->sector->soundorg, sfx_doropn);
                break;

            case genBlazeCdO:
                door->direction = 1;
                S_StartSound(&door->sector->soundorg, sfx_bdopn);
                break;

            default:
                break;
            }
        }
        break;

    case 2:
        //  INITIAL WAIT
        if (!--door->topcountdown) {
            switch (door->type) {
            case raiseIn5Mins:
                door->direction = 1;
                door->type = normal;
                S_StartSound(&door->sector->soundorg, sfx_doropn);
                break;

            default:
                break;
            }
        }
        break;

    case -1:
        // DOWN
        res = T_MovePlane(door->sector, door->speed, door->sector->floorheight, false, 1,
                          door->direction);
        if (res == pastdest) {
            switch (door->type) {
            case blazeRaise:
            case blazeClose:
                endDoor(door);
                // Boom plays the closing sound once (as it started).
                if (!P_Rules().boom)
                    S_StartSound(&door->sector->soundorg, sfx_bdcls);
                break;

            case genBlazeRaise:
            case genBlazeClose:
                endDoor(door);
                break;

            case normal:
            case close:
            case genRaise:
            case genClose:
                endDoor(door);
                break;

            case close30ThenOpen:
                door->direction = 0;
                door->topcountdown = 35 * 30;
                break;

            case genCdO:
            case genBlazeCdO:
                door->direction = 0;
                door->topcountdown = door->topwait;
                break;

            default:
                break;
            }
            if (door->lighttag && door->topheight - door->sector->floorheight)
                lightTurnOnPartway(door->line, 0);
        } else if (res == crushed) {
            switch (door->type) {
            case blazeClose:
            case close: // DO NOT GO BACK UP!
            case genClose:
            case genBlazeClose:
                break;

            case blazeRaise:
            case genBlazeRaise:
                if (P_Rules().boom) {
                    door->direction = 1;
                    S_StartSound(&door->sector->soundorg, sfx_bdopn);
                    break;
                }
                [[fallthrough]];
            default:
                door->direction = 1;
                S_StartSound(&door->sector->soundorg, sfx_doropn);
                break;
            }
        }
        break;

    case 1:
        // UP
        res = T_MovePlane(door->sector, door->speed, door->topheight, false, 1, door->direction);

        if (res == pastdest) {
            switch (door->type) {
            case blazeRaise:
            case normal:
            case genRaise:
            case genBlazeRaise:
                door->direction = 0; // wait at top
                door->topcountdown = door->topwait;
                break;

            case close30ThenOpen:
            case blazeOpen:
            case open:
            case genBlazeOpen:
            case genOpen:
            case genCdO:
            case genBlazeCdO:
                endDoor(door);
                break;

            default:
                break;
            }
            if (door->lighttag && door->topheight - door->sector->floorheight)
                lightTurnOnPartway(door->line, FRACUNIT);
        }
        break;
    }
}


//
// EV_DoLockedDoor
// Move a locked door up/down
//

int EV_DoLockedDoor(line_t* line, vldoor_e type, mobj_t* thing)
{
    player_t* p;

    p = thing->player;

    if (!p)
        return 0;

    switch (line->special) {
    case 99: // Blue Lock
    case 133:
        if (!p)
            return 0;
        if (!p->cards[it_bluecard] && !p->cards[it_blueskull]) {
            p->message = PD_BLUEO;
            S_StartSound(nullptr, sfx_oof);
            return 0;
        }
        break;

    case 134: // Red Lock
    case 135:
        if (!p)
            return 0;
        if (!p->cards[it_redcard] && !p->cards[it_redskull]) {
            p->message = PD_REDO;
            S_StartSound(nullptr, sfx_oof);
            return 0;
        }
        break;

    case 136: // Yellow Lock
    case 137:
        if (!p)
            return 0;
        if (!p->cards[it_yellowcard] && !p->cards[it_yellowskull]) {
            p->message = PD_YELLOWO;
            S_StartSound(nullptr, sfx_oof);
            return 0;
        }
        break;
    }

    return EV_DoDoor(line, type);
}


int EV_DoDoor(line_t* line, vldoor_e type)
{
    int secnum, rtn;
    sector_t* sec;
    vldoor_t* door;

    secnum = -1;
    rtn = 0;

    while ((secnum = P_FindSectorFromLineTag(line, secnum)) >= 0) {
        sec = &P_Level().sectors[secnum];
        if (P_CeilingData(sec))
            continue;


        // new door thinker
        rtn = 1;
        door = newDoor(sec);
        door->type = type;
        door->topwait = VDOORWAIT;
        door->speed = VDOORSPEED;
        door->line = line;

        switch (type) {
        case blazeClose:
            door->topheight = P_FindLowestCeilingSurrounding(sec);
            door->topheight -= 4 * FRACUNIT;
            door->direction = -1;
            door->speed = VDOORSPEED * 4;
            S_StartSound(&door->sector->soundorg, sfx_bdcls);
            break;

        case close:
            door->topheight = P_FindLowestCeilingSurrounding(sec);
            door->topheight -= 4 * FRACUNIT;
            door->direction = -1;
            S_StartSound(&door->sector->soundorg, sfx_dorcls);
            break;

        case close30ThenOpen:
            door->topheight = sec->ceilingheight;
            door->direction = -1;
            S_StartSound(&door->sector->soundorg, sfx_dorcls);
            break;

        case blazeRaise:
        case blazeOpen:
            door->direction = 1;
            door->topheight = P_FindLowestCeilingSurrounding(sec);
            door->topheight -= 4 * FRACUNIT;
            door->speed = VDOORSPEED * 4;
            if (door->topheight != sec->ceilingheight)
                S_StartSound(&door->sector->soundorg, sfx_bdopn);
            break;

        case normal:
        case open:
            door->direction = 1;
            door->topheight = P_FindLowestCeilingSurrounding(sec);
            door->topheight -= 4 * FRACUNIT;
            if (door->topheight != sec->ceilingheight)
                S_StartSound(&door->sector->soundorg, sfx_doropn);
            break;

        default:
            break;
        }
    }
    return rtn;
}


//
// EV_VerticalDoor : open a door manually, no tag value
//
void EV_VerticalDoor(line_t* line, mobj_t* thing)
{
    player_t* player;
    sector_t* sec;
    vldoor_t* door;
    int side;

    side = 0; // only front sides can be used

    //	Check for locks
    player = thing->player;

    switch (line->special) {
    case 26: // Blue Lock
    case 32:
        if (!player)
            return;

        if (!player->cards[it_bluecard] && !player->cards[it_blueskull]) {
            player->message = PD_BLUEK;
            S_StartSound(nullptr, sfx_oof);
            return;
        }
        break;

    case 27: // Yellow Lock
    case 34:
        if (!player)
            return;

        if (!player->cards[it_yellowcard] && !player->cards[it_yellowskull]) {
            player->message = PD_YELLOWK;
            S_StartSound(nullptr, sfx_oof);
            return;
        }
        break;

    case 28: // Red Lock
    case 33:
        if (!player)
            return;

        if (!player->cards[it_redcard] && !player->cards[it_redskull]) {
            player->message = PD_REDK;
            S_StartSound(nullptr, sfx_oof);
            return;
        }
        break;
    }

    if (P_Rules().boom && line->sidenum[1] == -1) {
        // A one-sided door line (the original games read past the sides).
        S_StartSound(nullptr, sfx_oof);
        return;
    }

    // if the sector has an active thinker, use it
    sec = P_Level().sides[line->sidenum[side ^ 1]].sector;

    if (P_CeilingData(sec)) {
        door = static_cast<vldoor_t*>(P_CeilingData(sec));
        switch (line->special) {
        case 1: // ONLY FOR "RAISE" DOORS, NOT "OPEN"s
        case 26:
        case 27:
        case 28:
        case 117:
            if (P_Rules().boom && !door->thinker.thinksAs<vldoor_t>()) {
                // Boom: another kind of ceiling mover (a crusher, a
                // generalized ceiling) is left alone.
                return;
            }
            if (door->direction == -1)
                door->direction = 1; // go back up
            else {
                if (!thing->player)
                    return; // JDC: bad guys never close doors

                door->direction = -1; // start going down immediately
            }
            return;
        }
    }

    // for proper sound
    switch (line->special) {
    case 117: // BLAZING DOOR RAISE
    case 118: // BLAZING DOOR OPEN
        S_StartSound(&sec->soundorg, sfx_bdopn);
        break;

    case 1: // NORMAL DOOR SOUND
    case 31:
        S_StartSound(&sec->soundorg, sfx_doropn);
        break;

    default: // LOCKED DOOR SOUND
        S_StartSound(&sec->soundorg, sfx_doropn);
        break;
    }


    // new door thinker
    door = newDoor(sec);
    door->direction = 1;
    door->speed = VDOORSPEED;
    door->topwait = VDOORWAIT;
    door->line = line;
    if (P_Rules().boom)
        door->lighttag = line->tag; // see lightTurnOnPartway

    switch (line->special) {
    case 1:
    case 26:
    case 27:
    case 28:
        door->type = normal;
        break;

    case 31:
    case 32:
    case 33:
    case 34:
        door->type = open;
        line->special = 0;
        break;

    case 117: // blazing door raise
        door->type = blazeRaise;
        door->speed = VDOORSPEED * 4;
        break;
    case 118: // blazing door open
        door->type = blazeOpen;
        line->special = 0;
        door->speed = VDOORSPEED * 4;
        break;
    default:
        door->lighttag = 0;
        break;
    }

    // find the top and bottom of the movement range
    door->topheight = P_FindLowestCeilingSurrounding(sec);
    door->topheight -= 4 * FRACUNIT;
}


//
// Spawn a door that closes after 30 seconds
//
void P_SpawnDoorCloseIn30(sector_t* sec)
{
    vldoor_t* door = newDoor(sec);

    sec->special = 0;

    door->direction = 0;
    door->type = normal;
    door->speed = VDOORSPEED;
    door->topcountdown = 30 * 35;
}

//
// Spawn a door that opens after 5 minutes
//
void P_SpawnDoorRaiseIn5Mins(sector_t* sec, int secnum)
{
    vldoor_t* door = newDoor(sec);

    sec->special = 0;

    door->direction = 2;
    door->type = raiseIn5Mins;
    door->speed = VDOORSPEED;
    door->topheight = P_FindLowestCeilingSurrounding(sec);
    door->topheight -= 4 * FRACUNIT;
    door->topwait = VDOORWAIT;
    door->topcountdown = 5 * 60 * 35;
}


//
// Boom's generalized locked doors: whether the player has the keys.
//
bool P_CanUnlockGenDoor(line_t* line, player_t* player)
{
    constexpr int LockedNKeys = 0x0200;
    constexpr int LockedKey = 0x01c0;
    // Whether a skull opens a card door (and the other way round).
    const bool skulliscard = (line->special & LockedNKeys) != 0;
    const auto& cards = player->cards;

    const char* message = nullptr;
    switch ((line->special & LockedKey) >> 6) {
    case 0: // any key
        if (!cards[it_redcard] && !cards[it_redskull] && !cards[it_bluecard] &&
            !cards[it_blueskull] && !cards[it_yellowcard] && !cards[it_yellowskull])
            message = PD_ANY;
        break;
    case 1: // red card
        if (!cards[it_redcard] && (!skulliscard || !cards[it_redskull]))
            message = skulliscard ? PD_REDK : PD_REDC;
        break;
    case 2: // blue card
        if (!cards[it_bluecard] && (!skulliscard || !cards[it_blueskull]))
            message = skulliscard ? PD_BLUEK : PD_BLUEC;
        break;
    case 3: // yellow card
        if (!cards[it_yellowcard] && (!skulliscard || !cards[it_yellowskull]))
            message = skulliscard ? PD_YELLOWK : PD_YELLOWC;
        break;
    case 4: // red skull
        if (!cards[it_redskull] && (!skulliscard || !cards[it_redcard]))
            message = skulliscard ? PD_REDK : PD_REDS;
        break;
    case 5: // blue skull
        if (!cards[it_blueskull] && (!skulliscard || !cards[it_bluecard]))
            message = skulliscard ? PD_BLUEK : PD_BLUES;
        break;
    case 6: // yellow skull
        if (!cards[it_yellowskull] && (!skulliscard || !cards[it_yellowcard]))
            message = skulliscard ? PD_YELLOWK : PD_YELLOWS;
        break;
    case 7: // all keys: the six, or the three colours
        if (!skulliscard &&
            (!cards[it_redcard] || !cards[it_redskull] || !cards[it_bluecard] ||
             !cards[it_blueskull] || !cards[it_yellowcard] || !cards[it_yellowskull]))
            message = PD_ALL6;
        if (skulliscard && ((!cards[it_redcard] && !cards[it_redskull]) ||
                            (!cards[it_bluecard] && !cards[it_blueskull]) ||
                            (!cards[it_yellowcard] && !cards[it_yellowskull])))
            message = PD_ALL3;
        break;
    }
    if (!message)
        return true;
    player->message = message;
    S_StartSound(player->mo, sfx_oof);
    return false;
}

} // namespace engine
