// SPDX-License-Identifier: GPL-2.0-or-later
//
// MBF's two sides: friendly monsters fight for the players, the others
// against both.
//
#include "play/p_monster.h"

#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/m_random.h"
#include "core/per_game.h"
#include "game/g_session.h"
#include "play/p_local.h"
#include "play/p_rules.h"
#include "render/r_state.h"

#include <vector>

namespace engine {

bool P_FriendInTheWay(mobj_t* actor)
{
    if (!(actor->flags & MF_FRIEND) || !actor->target)
        return false;
    P_AimLineAttack(actor, R_PointToAngle2(actor->x, actor->y, actor->target->x, actor->target->y),
                    P_AproxDistance(actor->x - actor->target->x, actor->y - actor->target->y));
    return linetarget && linetarget != actor->target &&
           !((linetarget->flags ^ actor->flags) & MF_FRIEND);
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
    // until the things change (P_ThingsGeneration: one added or removed, a
    // player's body taken, a side or kind changed): a monster that sees no
    // player looks here, and going through every thing each time was most
    // of a big map's tic on a PSP (Legacy of Rust's MAP12: 343 monsters,
    // 1,250 things); made again each tic, it still went through them all.
    static std::vector<mobj_t*> sides[2]; // [0] not friends, [1] friends
    static unsigned madeFor = 0;
    PER_GAME(sides, madeFor);
    const auto makeSides = [](std::vector<mobj_t*>(&lists)[2]) {
        lists[0].clear();
        lists[1].clear();
        for (mobj_t* mo : P_Mobjs())
            if (!mo->player && (mo->flags & MF_COUNTKILL || mo->type == MT_SKULL))
                lists[(mo->flags & MF_FRIEND) ? 1 : 0].push_back(mo);
    };
    if (madeFor != P_ThingsGeneration()) {
        makeSides(sides);
        madeFor = P_ThingsGeneration();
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

bool P_LookForTargets(mobj_t* actor, bool allaround)
{
    if (actor->flags & MF_FRIEND)
        return lookForMonsters(actor, allaround) || lookForLeader(actor, allaround);
    return P_LookForPlayers(actor, allaround) || lookForMonsters(actor, allaround);
}

bool P_ReconsiderTarget(mobj_t* actor)
{
    const MbfOptions& opt = P_Rules().options;
    if (opt.helpFriends && helpFriend(actor))
        return true;
    if (actor->pursuecount) {
        actor->pursuecount--;
        return false;
    }
    actor->pursuecount = BASETHRESHOLD;
    mobj_t* t = actor->target;
    const bool keep = t && t->health > 0 &&
                      ((opt.compPursuit && !G_Session().netgame) ||
                       (((t->flags ^ actor->flags) & MF_FRIEND ||
                         (!(actor->flags & MF_FRIEND) && opt.monsterInfighting)) &&
                        P_CheckSight(actor, t)));
    if (!keep && P_LookForTargets(actor, true))
        return true;
    if (!actor->info->missilestate && (actor->flags & MF_FRIEND)) {
        if (actor->flags & MF_JUSTHIT)
            actor->flags &= ~MF_JUSTHIT;
        else if (lookForLeader(actor, true))
            return true;
    }
    return false;
}

bool P_FightsBack(const mobj_t* actor)
{
    return !(actor->flags & MF_FRIEND) ||
           (actor->target->health > 0 &&
            (!(actor->target->flags & MF_FRIEND) ||
             (actor->target->player ? P_Random() > 128
                                    : !(actor->target->flags & MF_JUSTHIT) && P_Random() > 128)));
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_seekAllAround, g_seeker);

} // namespace engine
