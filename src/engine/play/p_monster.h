// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a monster decides between its actions, shared by its files:
//   p_enemy.cpp   the original's looking, chasing and attacks;
//   p_targets.cpp MBF's two sides: whom to fight, whom to follow;
//   p_footing.cpp MBF's and MBF21's care in walking: lifts, crushers, drops.
// MBF's are asked only where its rules are played (P_Rules().mbf), except
// P_Step and P_FriendInTheWay, which see to it themselves.
//
#pragma once

#include "play/p_play.h"

namespace engine {

// The way a monster walks (mobj_t::movedir).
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

// --- p_enemy.cpp: the original's ---

// A step in the monster's direction: false if the way is blocked.
boolean P_Move(mobj_t* actor);
// A player in view becomes the target (all around, or only in front).
boolean P_LookForPlayers(mobj_t* actor, boolean allaround);

// --- p_targets.cpp: whom to fight ---

// Friends look for enemies, then their player; enemies for players, then
// friends. True: there is a new target.
bool P_LookForTargets(mobj_t* actor, bool allaround);
// While chasing: now and then a target is given up for another (MBF21's
// pursuit: only once it dies), a hurt ally is helped, a melee friend
// returns to its player. True: there is a new target.
bool P_ReconsiderTarget(mobj_t* actor);
// Just hit by its target: whether it shoots back (at a friend: sometimes).
bool P_FightsBack(const mobj_t* actor);
// A friend whose shot at its target would hit another friend first.
bool P_FriendInTheWay(mobj_t* actor);

// --- p_footing.cpp: where to step ---

// P_Move; by MBF's rules a monster riding its target's lift then stays on
// it, and one under a crusher gets out.
boolean P_Step(mobj_t* actor);
// The way to the target (deltax, deltay), changed: away from a drop, a
// friend keeping its distance, a shooter backing off from a melee attacker.
void P_AdjustChase(mobj_t* actor, fixed_t& deltax, fixed_t& deltay);

} // namespace engine
