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
//	Moving object handling. Spawn functions.
//
//-----------------------------------------------------------------------------

#include "sys/i_system.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "core/m_random.h"

#include "core/doomdef.h"
#include "play/p_local.h"
#include "play/p_predict.h"
#include "play/p_scroll.h"
#include "play/p_mbf.h"
#include "game/g_demo.h"
#include "core/sounds.h"

#include "ui/st_stuff.h"
#include "ui/hu_stuff.h"

#include "sound/s_sound.h"

#include "core/doomstat.h"
#include "game/d_options.h"
#include "game/g_session.h"
#include "play/p_rules.h"

namespace engine {


void G_PlayerReborn(int player);
void P_SpawnMapThing(mapthing_t* mthing);


//
// P_SetMobjState
// Returns true if the mobj is still present.
//

boolean P_SetMobjState(mobj_t* mobj, statenum_t state)
{
    const state_t* st;

    do {
        if (state == S_NULL) {
            mobj->state = nullptr;
            P_RemoveMobj(mobj);
            return false;
        }

        st = &states[state];
        mobj->state = st;
        mobj->tics = st->tics;
        mobj->sprite = st->sprite;
        mobj->frame = st->frame;

        // Modified handling.
        // Call action functions when the state is set
        if (st->action.mobj)
            st->action.mobj(mobj);

        state = st->nextstate;
    } while (!mobj->tics);

    return true;
}


//
// P_ExplodeMissile
//
static void P_ExplodeMissile(mobj_t* mo)
{
    mo->momx = mo->momy = mo->momz = 0;

    P_SetMobjState(mo, static_cast<statenum_t>(mobjinfo[mo->type].deathstate));

    mo->tics -= P_Random() & 3;

    if (mo->tics < 1)
        mo->tics = 1;

    mo->flags &= ~MF_MISSILE;

    if (mo->info->deathsound)
        S_StartSound(mo, mo->info->deathsound);
}


//
// P_XYMovement
//
constexpr auto STOPSPEED = 0x1000;
constexpr auto FRICTION = 0xe800;

static void P_XYMovement(mobj_t* mo)
{
    fixed_t ptryx;
    fixed_t ptryy;
    player_t* player;
    fixed_t xmove;
    fixed_t ymove;

    if (!mo->momx && !mo->momy) {
        if (mo->flags & MF_SKULLFLY) {
            // the skull slammed into something
            mo->flags &= ~MF_SKULLFLY;
            mo->momx = mo->momy = mo->momz = 0;

            P_SetMobjState(mo, static_cast<statenum_t>(mo->info->spawnstate));
        }
        return;
    }

    player = mo->player;

    if (mo->momx > MAXMOVE)
        mo->momx = MAXMOVE;
    else if (mo->momx < -MAXMOVE)
        mo->momx = -MAXMOVE;

    if (mo->momy > MAXMOVE)
        mo->momy = MAXMOVE;
    else if (mo->momy < -MAXMOVE)
        mo->momy = -MAXMOVE;

    xmove = mo->momx;
    ymove = mo->momy;

    do {
        if (xmove > MAXMOVE / 2 || ymove > MAXMOVE / 2) {
            ptryx = mo->x + xmove / 2;
            ptryy = mo->y + ymove / 2;
            xmove >>= 1;
            ymove >>= 1;
        } else {
            ptryx = mo->x + xmove;
            ptryy = mo->y + ymove;
            xmove = ymove = 0;
        }

        if (!P_TryMove(mo, ptryx, ptryy, true)) {
            // blocked move
            if (mo->flags & MF_BOUNCES && !(mo->flags & MF_MISSILE)) {
                // MBF: bounce off the wall (reflected about it; things that
                // fall keep half of it).
                if (blockline) {
                    const fixed_t ldx = blockline->dx >> FRACBITS;
                    const fixed_t ldy = blockline->dy >> FRACBITS;
                    const fixed_t r = (ldx * mo->momx + ldy * mo->momy) / (ldx * ldx + ldy * ldy);
                    const fixed_t x = FixedMul(r, blockline->dx);
                    const fixed_t y = FixedMul(r, blockline->dy);
                    mo->momx = x * 2 - mo->momx;
                    mo->momy = y * 2 - mo->momy;
                    if (!(mo->flags & MF_NOGRAVITY)) {
                        mo->momx = (mo->momx + x) / 2;
                        mo->momy = (mo->momy + y) / 2;
                    }
                } else {
                    mo->momx = mo->momy = 0;
                }
            } else if (mo->player) { // try to slide along it
                P_SlideMove(mo);
            } else if (mo->flags & MF_MISSILE) {
                // explode a missile
                if (ceilingline && ceilingline->backsector &&
                    ceilingline->backsector->ceilingpic == R_Data().skyflatnum) {
                    // Hack to prevent missiles exploding
                    // against the sky.
                    // Does not handle sky floors.
                    P_RemoveMobj(mo);
                    return;
                }
                P_ExplodeMissile(mo);
            } else
                mo->momx = mo->momy = 0;
        }
    } while (xmove || ymove);

    // slow down
    if (player && player->cheats & CF_NOMOMENTUM) {
        // debug option for no sliding at all
        mo->momx = mo->momy = 0;
        return;
    }

    if (mo->flags & (MF_MISSILE | MF_SKULLFLY))
        return; // no friction for missiles ever

    if (mo->z > mo->floorz)
        return; // no friction when airborne

    // MBF: also bouncers over a drop and things tipping off a ledge.
    if (mo->flags & MF_CORPSE ||
        (P_Rules().mbf &&
         ((mo->flags & MF_BOUNCES && mo->z > mo->dropoffz) || mo->intflags & MIF_FALLING))) {
        // do not stop sliding
        //  if halfway off a step with some momentum
        if (mo->momx > FRACUNIT / 4 || mo->momx < -FRACUNIT / 4 || mo->momy > FRACUNIT / 4 ||
            mo->momy < -FRACUNIT / 4) {
            if (mo->floorz != mo->subsector->sector->floorheight)
                return;
        }
    }

    if (mo->momx > -STOPSPEED && mo->momx < STOPSPEED && mo->momy > -STOPSPEED &&
        mo->momy < STOPSPEED &&
        (!player || (player->cmd.forwardmove == 0 && player->cmd.sidemove == 0))) {
        // if in a walking frame, stop moving
        if (player && (unsigned)((player->mo->state - states) - S_PLAY_RUN1) < 4 && !P_Predicting())
            P_SetMobjState(player->mo, S_PLAY);

        mo->momx = 0;
        mo->momy = 0;
    } else {
        // (Boom maps: a player on ice or mud slides more or less.)
        const fixed_t friction = P_Rules().boom ? P_GetFriction(mo, nullptr) : FRICTION;
        mo->momx = FixedMul(mo->momx, friction);
        mo->momy = FixedMul(mo->momy, friction);
    }
}

//
// P_ZMovement
//
static void P_ZMovement(mobj_t* mo)
{
    fixed_t dist;
    fixed_t delta;

    if (mo->flags & MF_BOUNCES && mo->momz) {
        // MBF's bouncing: off floors (losing speed by how it floats) and
        // ceilings; touchy ones go off when they land.
        mo->z += mo->momz;
        if (mo->z <= mo->floorz) {
            mo->z = mo->floorz;
            if (mo->momz < 0) {
                mo->momz = -mo->momz;
                if (!(mo->flags & MF_NOGRAVITY)) {
                    const fixed_t keep =
                        mo->flags & MF_FLOAT
                            ? (mo->flags & MF_DROPOFF ? static_cast<fixed_t>(FRACUNIT * .85)
                                                      : static_cast<fixed_t>(FRACUNIT * .70))
                            : static_cast<fixed_t>(FRACUNIT * .45);
                    mo->momz = FixedMul(mo->momz, keep);
                    if (std::abs(mo->momz) <= mo->info->mass * (GRAVITY * 4 / 256))
                        mo->momz = 0;
                }
                if (mo->flags & MF_TOUCHY && mo->intflags & MIF_ARMED && mo->health > 0)
                    P_DamageMobj(mo, nullptr, nullptr, mo->health);
                return;
            }
        } else if (mo->z >= mo->ceilingz - mo->height) {
            mo->z = mo->ceilingz - mo->height;
            if (mo->momz > 0) {
                if (mo->subsector->sector->ceilingpic != R_Data().skyflatnum)
                    mo->momz = -mo->momz;
                else if (mo->flags & MF_MISSILE)
                    P_RemoveMobj(mo);
                else if (mo->flags & MF_NOGRAVITY)
                    mo->momz = -mo->momz;
                return;
            }
        } else {
            if (!(mo->flags & MF_NOGRAVITY))
                mo->momz -= mo->info->mass * (GRAVITY / 256);
            return;
        }
    }

    // check for smooth step up
    if (mo->player && mo->z < mo->floorz) {
        mo->player->viewheight -= mo->floorz - mo->z;

        mo->player->deltaviewheight = (VIEWHEIGHT - mo->player->viewheight) >> 3;
    }

    // adjust height
    mo->z += mo->momz;

    if (mo->flags & MF_FLOAT && mo->target) {
        // float down towards target if too close
        if (!(mo->flags & MF_SKULLFLY) && !(mo->flags & MF_INFLOAT)) {
            dist = P_AproxDistance(mo->x - mo->target->x, mo->y - mo->target->y);

            delta = (mo->target->z + (mo->height >> 1)) - mo->z;

            if (delta < 0 && dist < -(delta * 3))
                mo->z -= FLOATSPEED;
            else if (delta > 0 && dist < (delta * 3))
                mo->z += FLOATSPEED;
        }
    }

    // clip movement
    if (mo->z <= mo->floorz) {
        // hit the floor

        // Note (id):
        //  somebody left this after the setting momz to 0,
        //  kinda useless there.
        // (Ultimate Doom's and Final Doom's executables: Doom II's and
        // registered Doom's v1.9 turn it round below instead, after the
        // stop, so a charging soul does not bounce off the floor.)
        const bool lateTurn = P_PlaysVersion(GameVersion::Doom19);
        if (!lateTurn && (mo->flags & MF_SKULLFLY)) {
            // the skull slammed into something
            mo->momz = -mo->momz;
        }

        if (mo->momz < 0 && mo->flags & MF_TOUCHY && mo->intflags & MIF_ARMED && mo->health > 0) {
            // MBF: a touchy thing landing goes off.
            P_DamageMobj(mo, nullptr, nullptr, mo->health);
            return;
        }
        if (mo->momz < 0) {
            if (mo->player && mo->momz < -GRAVITY * 8) {
                // Squat down.
                // Decrease viewheight for a moment
                // after hitting the ground (hard),
                // and utter appropriate sound.
                mo->player->deltaviewheight = mo->momz >> 3;
                if (!P_Predicting())
                    S_StartSound(mo, sfx_oof);
            }
            mo->momz = 0;
        }
        mo->z = mo->floorz;
        // (So a soul charging at a rising floor turns downwards.)
        if (lateTurn && (mo->flags & MF_SKULLFLY))
            mo->momz = -mo->momz;

        if ((mo->flags & MF_MISSILE) && !(mo->flags & MF_NOCLIP)) {
            P_ExplodeMissile(mo);
            return;
        }
    } else if (!(mo->flags & MF_NOGRAVITY)) {
        // (MBF21's LOGRAV: an eighth of it.)
        const fixed_t gravity = mo->flags2 & MF2_LOGRAV ? GRAVITY / 8 : GRAVITY;
        if (mo->momz == 0)
            mo->momz = -gravity * 2;
        else
            mo->momz -= gravity;
    }

    if (mo->z + mo->height > mo->ceilingz) {
        // hit the ceiling
        if (mo->momz > 0)
            mo->momz = 0;
        {
            mo->z = mo->ceilingz - mo->height;
        }

        if (mo->flags & MF_SKULLFLY) { // the skull slammed into something
            mo->momz = -mo->momz;
        }

        if ((mo->flags & MF_MISSILE) && !(mo->flags & MF_NOCLIP)) {
            P_ExplodeMissile(mo);
            return;
        }
    }
}


//
// P_NightmareRespawn
//
static void P_NightmareRespawn(mobj_t* mobj)
{
    fixed_t x;
    fixed_t y;
    fixed_t z;
    subsector_t* ss;
    mobj_t* mo;
    mapthing_t* mthing;

    x = mobj->spawnpoint.x << FRACBITS;
    y = mobj->spawnpoint.y << FRACBITS;

    // somthing is occupying it's position?
    if (!P_CheckPosition(mobj, x, y))
        return; // no respwan

    // spawn a teleport fog at old spot
    // because of removal of the body?
    mo = P_SpawnMobj(mobj->x, mobj->y, mobj->subsector->sector->floorheight, MT_TFOG);
    // initiate teleport sound
    S_StartSound(mo, sfx_telept);

    // spawn a teleport fog at the new spot
    ss = R_PointInSubsector(x, y);

    mo = P_SpawnMobj(x, y, ss->sector->floorheight, MT_TFOG);

    S_StartSound(mo, sfx_telept);

    // spawn the new monster
    mthing = &mobj->spawnpoint;

    // spawn it
    if (mobj->info->flags & MF_SPAWNCEILING)
        z = ONCEILINGZ;
    else
        z = ONFLOORZ;

    // inherit attributes from deceased one
    mo = P_SpawnMobj(x, y, z, mobj->type);
    mo->spawnpoint = mobj->spawnpoint;
    mo->angle = ANG45 * (mthing->angle / 45);

    if (mthing->options & MTF_AMBUSH)
        mo->flags |= MF_AMBUSH;

    mo->reactiontime = 18;

    // remove the old monster,
    P_RemoveMobj(mobj);
}


//
// P_MobjThinker
//
// PREDICTION's step (play/p_predict): P_MobjThinker's movement alone.
void P_MobjMoveOnly(mobj_t* mobj)
{
    if (mobj->momx || mobj->momy)
        P_XYMovement(mobj);
    if (mobj->z != mobj->floorz || mobj->momz)
        P_ZMovement(mobj);
}

void P_MobjThinker(mobj_t* mobj)
{
    // momentum movement
    if (mobj->momx || mobj->momy || (mobj->flags & MF_SKULLFLY)) {
        P_XYMovement(mobj);

        // FIXME: decent NOP/nullptr/Nil function pointer please.
        if (mobj->thinker.isRemoved())
            return; // mobj was removed
    }
    mobj->intflags &= ~MIF_SCROLLING; // (the scrollers mark it again)
    if ((mobj->z != mobj->floorz) || mobj->momz) {
        P_ZMovement(mobj);

        // FIXME: decent NOP/nullptr/Nil function pointer please.
        if (mobj->thinker.isRemoved())
            return; // mobj was removed
    } else if (!(mobj->momx | mobj->momy) && !(mobj->health > 0 && mobj->info->seestate)) {
        // MBF: a lifeless thing at rest is armed (touchy ones go off when
        // touched from now on), and one hanging over a ledge tips off it.
        mobj->intflags |= MIF_ARMED;
        if (P_Rules().mbf && !P_Rules().options.compFalloff && mobj->z > mobj->dropoffz &&
            !(mobj->flags & MF_NOGRAVITY)) {
            P_ApplyTorque(mobj);
        } else {
            mobj->intflags &= ~MIF_FALLING;
            mobj->gear = 0;
        }
    }

    // MBF21: floors that kill the monsters walking on them.
    if (P_Rules().mbf21 && !mobj->player && (mobj->flags & MF_SHOOTABLE) &&
        !(mobj->flags & MF_FLOAT) && mobj->z == mobj->floorz &&
        (mobj->subsector->sector->special & KILL_MONSTERS_MASK)) {
        P_DamageMobj(mobj, nullptr, nullptr, 10000);
        if (mobj->thinker.isRemoved())
            return;
    }


    // cycle through states,
    // calling action functions at transitions
    if (mobj->tics != -1) {
        mobj->tics--;

        // you can cycle through multiple states in a tic
        if (!mobj->tics)
            if (!P_SetMobjState(mobj, mobj->state->nextstate))
                return; // freed itself
    } else {
        // check for nightmare respawn
        if (!(mobj->flags & MF_COUNTKILL))
            return;

        if (!G_Session().respawnmonsters)
            return;

        mobj->movecount++;

        if (mobj->movecount < mobj->info->minrespawntics)
            return;

        if (P_LevelState().leveltime & 31)
            return;

        if (P_Random() > mobj->info->respawndice)
            return;

        if (mobj->info->id24flags & MF_ID24_NORESPAWN)
            return; // (ID24: never; after the roll, as DOOM Retro has it)

        P_NightmareRespawn(mobj);
    }
}


//
// P_SpawnMobj
//
mobj_t* P_SpawnMobj(fixed_t x, fixed_t y, fixed_t z, mobjtype_t type)
{
    mobj_t* mobj;
    const state_t* st;
    const mobjinfo_t* info;

    mobj = Z_New<mobj_t>(PU_LEVEL);
    memset(mobj, 0, sizeof(*mobj));
    info = &mobjinfo[type];

    mobj->type = type;
    mobj->info = info;
    mobj->x = x;
    mobj->y = y;
    mobj->radius = info->radius;
    mobj->height = info->height;
    mobj->flags = info->flags;
    mobj->flags2 = info->flags2;
    // MBF's flags act only in MBF's games (the original games left the
    // bits unused); there, players are friends.
    if (!P_Rules().mbf)
        mobj->flags &= ~(MF_BOUNCES | MF_FRIEND | MF_TOUCHY);
    else if (type == MT_PLAYER)
        mobj->flags |= MF_FRIEND;
    mobj->health = info->spawnhealth;

    if (G_Session().gameskill != sk_nightmare)
        mobj->reactiontime = info->reactiontime;

    mobj->lastlook = P_Random() % MAXPLAYERS;
    // do not set the state with P_SetMobjState,
    // because action routines can not be called yet
    st = &states[info->spawnstate];

    mobj->state = st;
    mobj->tics = st->tics;
    mobj->sprite = st->sprite;
    mobj->frame = st->frame;

    // set subsector and/or block links
    P_SetThingPosition(mobj);

    mobj->floorz = mobj->subsector->sector->floorheight;
    mobj->dropoffz = mobj->floorz;
    mobj->ceilingz = mobj->subsector->sector->ceilingheight;

    if (z == ONFLOORZ)
        mobj->z = mobj->floorz;
    else if (z == ONCEILINGZ)
        mobj->z = mobj->ceilingz - mobj->info->height;
    else
        mobj->z = z;

    mobj->thinker.start<mobj_t>();

    P_AddThinker(&mobj->thinker);

    return mobj;
}


//
// P_RemoveMobj
//
static mapthing_t itemrespawnque[ITEMQUESIZE];
static int itemrespawntime[ITEMQUESIZE];
int iquehead;
int iquetail;


void P_RemoveMobj(mobj_t* mobj)
{
    if ((mobj->flags & MF_SPECIAL) && !(mobj->flags & MF_DROPPED) && (mobj->type != MT_INV) &&
        (mobj->type != MT_INS)) {
        itemrespawnque[iquehead] = mobj->spawnpoint;
        itemrespawntime[iquehead] = P_LevelState().leveltime;
        iquehead = (iquehead + 1) & (ITEMQUESIZE - 1);

        // lose one off the end?
        if (iquehead == iquetail)
            iquetail = (iquetail + 1) & (ITEMQUESIZE - 1);
    }

    // unlink from sector and block lists
    P_UnsetThingPosition(mobj);

    // stop any playing sound
    S_StopSound(mobj);

    // free block
    P_RemoveThinker(&mobj->thinker);
}


//
// P_RespawnSpecials
//
void P_RespawnSpecials()
{
    fixed_t x;
    fixed_t y;
    fixed_t z;

    subsector_t* ss;
    mobj_t* mo;
    mapthing_t* mthing;

    int i;

    // only respawn items in deathmatch
    if (G_Session().deathmatch != 2)
        return; //

    // nothing left to respawn?
    if (iquehead == iquetail)
        return;

    // wait at least 30 seconds
    if (P_LevelState().leveltime - itemrespawntime[iquetail] < 30 * 35)
        return;

    mthing = &itemrespawnque[iquetail];

    x = mthing->x << FRACBITS;
    y = mthing->y << FRACBITS;

    // spawn a teleport fog at the new spot
    ss = R_PointInSubsector(x, y);
    mo = P_SpawnMobj(x, y, ss->sector->floorheight, MT_IFOG);
    S_StartSound(mo, sfx_itmbk);

    // find which type to spawn
    for (i = 0; i < nummobjtypes; i++) {
        if (mthing->type == mobjinfo[i].doomednum)
            break;
    }

    // spawn it
    if (mobjinfo[i].flags & MF_SPAWNCEILING)
        z = ONCEILINGZ;
    else
        z = ONFLOORZ;

    mo = P_SpawnMobj(x, y, z, static_cast<mobjtype_t>(i));
    mo->spawnpoint = *mthing;
    mo->angle = ANG45 * (mthing->angle / 45);

    // pull it from the que
    iquetail = (iquetail + 1) & (ITEMQUESIZE - 1);
}


//
// P_SpawnPlayer
// Called when a player is spawned on the level.
// Most of the player structure stays unchanged
//  between levels.
//
void P_SpawnPlayer(const mapthing_t* mthing)
{
    player_t* p;
    fixed_t x;
    fixed_t y;
    fixed_t z;

    mobj_t* mobj;

    int i;

    // not playing?
    if (!G_Session().playeringame[mthing->type - 1])
        return;

    p = &players[mthing->type - 1];

    if (p->playerstate == PST_REBORN)
        G_PlayerReborn(mthing->type - 1);

    x = mthing->x << FRACBITS;
    y = mthing->y << FRACBITS;
    z = ONFLOORZ;
    mobj = P_SpawnMobj(x, y, z, MT_PLAYER);

    // set color translations for player sprites
    if (mthing->type > 1)
        mobj->flags |= (mthing->type - 1) << MF_TRANSSHIFT;

    mobj->angle = ANG45 * (mthing->angle / 45);
    mobj->player = p;
    P_ThingsChanged(); // (a player's)
    mobj->health = p->health;

    p->mo = mobj;
    p->playerstate = PST_LIVE;
    p->refire = 0;
    p->message = nullptr;
    p->damagecount = 0;
    p->bonuscount = 0;
    p->extralight = 0;
    p->fixedcolormap = 0;
    p->viewheight = VIEWHEIGHT;

    // setup gun psprite
    P_SetupPsprites(p);

    // give all cards in death match mode
    if (G_Session().deathmatch)
        for (i = 0; i < NUMCARDS; i++)
            p->cards[i] = true;

    if (mthing->type - 1 == G_Session().consoleplayer) {
        // wake up the status bar
        ST_Start();
        // wake up the heads up text
        HU_Start();
    }
}


//
// P_SpawnMapThing
// The fields of the mapthing should
// already be in host byte order.
//
void P_SpawnMapThing(mapthing_t* mthing)
{
    int i;
    int bit;
    mobj_t* mobj;
    fixed_t x;
    fixed_t y;
    fixed_t z;

    // count deathmatch start positions
    if (mthing->type == 11) {
        if (P_LevelState().deathmatch_p < &P_LevelState().deathmatchstarts[10]) {
            memcpy(P_LevelState().deathmatch_p, mthing, sizeof(*mthing));
            P_EditLevelState().deathmatch_p++;
        }
        return;
    }

    // check for players specially
    if (mthing->type <= 4) {
        // save spots for respawning in network games
        P_EditLevelState().playerstarts[mthing->type - 1] = *mthing;
        if (!G_Session().deathmatch)
            P_SpawnPlayer(mthing);

        return;
    }

    // check for apropriate skill level
    if (!G_Session().netgame && (mthing->options & 16))
        return;

    // Boom's flags: not in deathmatch (32), not in cooperative (64). The
    // original games ignore them, and so do demos on their maps; editors
    // of the time could leave junk in the bits, which bit 256 betrays.
    if ((P_Rules().boom || (!G_DemoPlayback() && !G_DemoRecording())) && !(mthing->options & 256)) {
        if (G_Session().deathmatch && (mthing->options & 32))
            return;
        if (G_Session().netgame && !G_Session().deathmatch && (mthing->options & 64))
            return;
    }

    if (G_Session().gameskill == sk_baby)
        bit = 1;
    else if (G_Session().gameskill == sk_nightmare)
        bit = 4;
    else
        bit = 1 << (G_Session().gameskill - 1);

    if (!(mthing->options & bit))
        return;

    // find which type to spawn
    for (i = 0; i < nummobjtypes; i++)
        if (mthing->type == mobjinfo[i].doomednum)
            break;

    if (i == nummobjtypes) {
        // Left out, as Boom does (the original games stop with an error;
        // newer formats have things this engine does not know).
        I_Printf("P_SpawnMapThing: Unknown type %i at (%i, %i)\n", mthing->type, mthing->x,
                 mthing->y);
        return;
    }

    // don't spawn keycards and players in deathmatch
    if (G_Session().deathmatch && mobjinfo[i].flags & MF_NOTDMATCH)
        return;

    // don't spawn any monsters if -nomonsters
    if (D_Options().nomonsters && (i == MT_SKULL || (mobjinfo[i].flags & MF_COUNTKILL))) {
        return;
    }

    // spawn it
    x = mthing->x << FRACBITS;
    y = mthing->y << FRACBITS;

    if (mobjinfo[i].flags & MF_SPAWNCEILING)
        z = ONCEILINGZ;
    else
        z = ONFLOORZ;

    mobj = P_SpawnMobj(x, y, z, static_cast<mobjtype_t>(i));
    mobj->spawnpoint = *mthing;

    // MBF: a friendly monster placed by the map (thing flag 128).
    if (P_Rules().mbf && (mthing->options & 128) && !(mthing->options & 256)) {
        mobj->flags |= MF_FRIEND;
        P_ThingsChanged(); // (its side)
    }

    if (mobj->tics > 0)
        mobj->tics = 1 + (P_Random() % mobj->tics);
    // (Friendly monsters are not there to be killed.)
    if ((mobj->flags & MF_COUNTKILL) && !(mobj->flags & MF_FRIEND))
        P_EditLevelState().totalkills++;
    if (mobj->flags & MF_COUNTITEM)
        P_EditLevelState().totalitems++;

    mobj->angle = ANG45 * (mthing->angle / 45);
    if (mthing->options & MTF_AMBUSH)
        mobj->flags |= MF_AMBUSH;
}


//
// GAME SPAWN FUNCTIONS
//


//
// P_SpawnPuff
//

void P_SpawnPuff(fixed_t x, fixed_t y, fixed_t z)
{
    mobj_t* th;

    z += ((P_Random() - P_Random()) << 10);

    th = P_SpawnMobj(x, y, z, MT_PUFF);
    th->momz = FRACUNIT;
    th->tics -= P_Random() & 3;

    if (th->tics < 1)
        th->tics = 1;

    // don't make punches spark on the wall
    if (attackrange == MELEERANGE)
        P_SetMobjState(th, S_PUFF3);
}


//
// P_SpawnBlood
//
void P_SpawnBlood(fixed_t x, fixed_t y, fixed_t z, int damage, const mobj_t* bleeder)
{
    mobj_t* th;

    z += ((P_Random() - P_Random()) << 10);
    th = P_SpawnMobj(x, y, z, MT_BLOOD);
    th->bloodcolor = bleeder ? bleeder->info->bloodcolor : 0;
    th->momz = FRACUNIT * 2;
    th->tics -= P_Random() & 3;

    if (th->tics < 1)
        th->tics = 1;

    if (damage <= 12 && damage >= 9)
        P_SetMobjState(th, S_BLOOD2);
    else if (damage < 9)
        P_SetMobjState(th, S_BLOOD3);
}


//
// P_CheckMissileSpawn
// Moves the missile forward a bit
//  and possibly explodes it right there.
//
static void P_CheckMissileSpawn(mobj_t* th)
{
    th->tics -= P_Random() & 3;
    if (th->tics < 1)
        th->tics = 1;

    // move a little forward so an angle can
    // be computed if it immediately explodes
    th->x += (th->momx >> 1);
    th->y += (th->momy >> 1);
    th->z += (th->momz >> 1);

    if (!P_TryMove(th, th->x, th->y))
        P_ExplodeMissile(th);
}


mobj_t* P_SubstNullMobj(mobj_t* mobj)
{
    if (mobj == nullptr) {
        static mobj_t dummy;
        dummy.x = 0;
        dummy.y = 0;
        dummy.z = 0;
        dummy.flags = 0;
        mobj = &dummy;
    }
    return mobj;
}

//
// P_SpawnMissile
//
mobj_t* P_SpawnMissile(mobj_t* source, mobj_t* dest, mobjtype_t type)
{
    mobj_t* th;
    angle_t an;
    int dist;

    th = P_SpawnMobj(source->x, source->y, source->z + 4 * 8 * FRACUNIT, type);

    if (th->info->seesound)
        S_StartSound(th, th->info->seesound);

    th->target = source; // where it came from
    an = R_PointToAngle2(source->x, source->y, dest->x, dest->y);

    // fuzzy player
    if (dest->flags & MF_SHADOW)
        an += (P_Random() - P_Random()) << 20;

    th->angle = an;
    an >>= ANGLETOFINESHIFT;
    th->momx = FixedMul(th->info->speed, finecosine[an]);
    th->momy = FixedMul(th->info->speed, finesine[an]);

    dist = P_AproxDistance(dest->x - source->x, dest->y - source->y);
    dist = dist / th->info->speed;

    if (dist < 1)
        dist = 1;

    th->momz = (dest->z - source->z) / dist;
    P_CheckMissileSpawn(th);

    return th;
}


//
// P_SpawnPlayerMissile
// Tries to aim at a nearby monster
//
mobj_t* P_SpawnPlayerMissile(mobj_t* source, mobjtype_t type)
{
    mobj_t* th;
    angle_t an;

    fixed_t x;
    fixed_t y;
    fixed_t z;
    fixed_t slope;

    // see which target is to be aimed at (MBF: looking past friends
    // first)
    int skip = P_Rules().mbf ? MF_FRIEND : 0;
    do {
        an = source->angle;
        slope = P_AimLineAttack(source, an, 16 * 64 * FRACUNIT, skip);

        if (!linetarget) {
            an += 1 << 26;
            slope = P_AimLineAttack(source, an, 16 * 64 * FRACUNIT, skip);

            if (!linetarget) {
                an -= 2 << 26;
                slope = P_AimLineAttack(source, an, 16 * 64 * FRACUNIT, skip);
            }

            if (!linetarget) {
                an = source->angle;
                slope = 0;
            }
        }
    } while (skip && (skip = 0, !linetarget));

    x = source->x;
    y = source->y;
    z = source->z + 4 * 8 * FRACUNIT;

    th = P_SpawnMobj(x, y, z, type);

    if (th->info->seesound)
        S_StartSound(th, th->info->seesound);

    th->target = source;
    th->angle = an;
    th->momx = FixedMul(th->info->speed, finecosine[an >> ANGLETOFINESHIFT]);
    th->momy = FixedMul(th->info->speed, finesine[an >> ANGLETOFINESHIFT]);
    th->momz = FixedMul(th->info->speed, slope);

    P_CheckMissileSpawn(th);
    return th;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(iquehead, iquetail, itemrespawnque, itemrespawntime);

} // namespace engine
