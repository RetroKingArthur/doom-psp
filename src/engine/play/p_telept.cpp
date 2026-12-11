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
//	Teleportation.
//
//-----------------------------------------------------------------------------

#include "core/doomdef.h"

#include "sound/s_sound.h"

#include "play/p_mbf.h"
#include "play/p_local.h"

#include <cstdlib>


// Data.
#include "core/sounds.h"

// State.
#include "render/r_state.h"
#include "play/p_rules.h"

namespace engine {


//
// TELEPORTATION
//
int EV_Teleport(line_t* line, int side, mobj_t* thing)
{
    int i;
    int tag;
    mobj_t* fog;
    unsigned an;
    sector_t* sector;
    fixed_t oldx;
    fixed_t oldy;
    fixed_t oldz;

    // don't teleport missiles
    if (thing->flags & MF_MISSILE)
        return 0;

    // Don't teleport if hit back of line,
    //  so you can get out of teleporter.
    if (side == 1)
        return 0;


    tag = line->tag;
    for (i = 0; i < P_Level().sectors.size(); i++) {
        if (P_Level().sectors[i].tag == tag) {
            for (mobj_t* const m : P_Mobjs()) {
                // not a teleportman
                if (m->type != MT_TELEPORTMAN)
                    continue;

                sector = m->subsector->sector;
                // wrong sector
                if (sector - P_Level().sectors != i)
                    continue;

                oldx = thing->x;
                oldy = thing->y;
                oldz = thing->z;

                if (!P_TeleportMove(thing, m->x, m->y))
                    return 0;

                // (The first Final Doom executable keeps the height.)
                if (!P_PlaysVersion(GameVersion::Final))
                    thing->z = thing->floorz;
                if (thing->player)
                    thing->player->viewz = thing->z + thing->player->viewheight;

                // spawn teleport fog at source and destination
                fog = P_SpawnMobj(oldx, oldy, oldz, MT_TFOG);
                S_StartSound(fog, sfx_telept);
                an = m->angle >> ANGLETOFINESHIFT;
                fog = P_SpawnMobj(m->x + 20 * finecosine[an], m->y + 20 * finesine[an], thing->z,
                                  MT_TFOG);

                // emit sound, where?
                S_StartSound(fog, sfx_telept);

                // don't move for a bit
                if (thing->player)
                    thing->reactiontime = 18;

                thing->angle = m->angle;
                thing->momx = thing->momy = thing->momz = 0;
                return 1;
            }
        }
    }
    return 0;
}


//
// Boom's silent teleporters
//

namespace {

// The teleport destination in the first tagged sector that has one.
mobj_t* teleportDestination(line_t* line)
{
    for (int i = -1; (i = P_FindSectorFromLineTag(line, i)) >= 0;)
        for (mobj_t* const m : P_Mobjs())
            if (m->type == MT_TELEPORTMAN && m->subsector->sector - P_Level().sectors == i)
                return m;
    return nullptr;
}

// The player's view after a silent teleport: same height above the
// floor, its bob not restarted.
void keepView(player_t* player)
{
    const fixed_t deltaviewheight = player->deltaviewheight;
    player->deltaviewheight = 0;
    P_CalcHeight(player);
    player->deltaviewheight = deltaviewheight;
}

} // namespace

int EV_SilentTeleport(line_t* line, int side, mobj_t* thing)
{
    if (side || thing->flags & MF_MISSILE)
        return 0;

    mobj_t* m = teleportDestination(line);
    if (!m)
        return 0;

    // Height above the floor, and the turn from the line to the
    // destination's angle, are kept.
    const fixed_t z = thing->z - thing->floorz;
    const angle_t angle = R_PointToAngle2(0, 0, line->dx, line->dy) - m->angle + ANG90;
    const fixed_t s = finesine[angle >> ANGLETOFINESHIFT];
    const fixed_t c = finecosine[angle >> ANGLETOFINESHIFT];
    const fixed_t momx = thing->momx;
    const fixed_t momy = thing->momy;
    player_t* player = thing->player;

    if (!P_TeleportMove(thing, m->x, m->y))
        return 0;

    thing->angle += angle;
    thing->z = z + thing->floorz;
    thing->momx = FixedMul(momx, c) - FixedMul(momy, s);
    thing->momy = FixedMul(momy, c) + FixedMul(momx, s);

    if (player && player->mo == thing)
        keepView(player);
    return 1;
}

int EV_SilentLineTeleport(line_t* line, int side, mobj_t* thing, bool reverse)
{
    constexpr int kFudge = 10;

    if (side || thing->flags & MF_MISSILE)
        return 0;

    for (int i = -1; (i = P_FindLineFromLineTag(line, i)) >= 0;) {
        line_t* l = &P_Level().lines[i];
        if (l == line || !l->backsector)
            continue;

        // Where along the line the thing crosses, and the turn between the
        // two lines.
        fixed_t pos = std::abs(line->dx) > std::abs(line->dy)
                          ? FixedDiv(thing->x - line->v1->x, line->dx)
                          : FixedDiv(thing->y - line->v1->y, line->dy);
        angle_t angle =
            R_PointToAngle2(0, 0, l->dx, l->dy) - R_PointToAngle2(0, 0, line->dx, line->dy);
        if (reverse)
            pos = FRACUNIT - pos;
        else
            angle += ANG180;

        fixed_t x = l->v2->x - FixedMul(pos, l->dx);
        fixed_t y = l->v2->y - FixedMul(pos, l->dy);
        const fixed_t s = finesine[angle >> ANGLETOFINESHIFT];
        const fixed_t c = finecosine[angle >> ANGLETOFINESHIFT];
        player_t* player = thing->player && thing->player->mo == thing ? thing->player : nullptr;

        // Arrive on the side of the exit line that the thing goes into: a
        // player stepping down lands on its lower side.
        const int stepdown = l->frontsector->floorheight < l->backsector->floorheight;
        const fixed_t z = thing->z - thing->floorz;
        const int exitSide = reverse || (player && stepdown);

        // Rounding can leave the point on the line's other side: nudge it.
        for (int fudge = kFudge; P_PointOnLineSide(x, y, l) != exitSide && --fudge >= 0;) {
            if (std::abs(l->dx) > std::abs(l->dy))
                y -= (l->dx < 0) != exitSide ? -1 : 1;
            else
                x += (l->dy < 0) != exitSide ? -1 : 1;
        }

        if (!P_TeleportMove(thing, x, y))
            return 0;

        thing->z = z + P_Level().sides[l->sidenum[stepdown]].sector->floorheight;
        thing->angle += angle;
        x = thing->momx;
        y = thing->momy;
        thing->momx = FixedMul(x, c) - FixedMul(y, s);
        thing->momy = FixedMul(y, c) + FixedMul(x, s);

        if (player)
            keepView(player);
        return 1;
    }
    return 0;
}

} // namespace engine
