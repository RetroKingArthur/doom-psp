// SPDX-License-Identifier: GPL-2.0-or-later
//
// MBF's and MBF21's thing actions and their helpers (p_mbf.cpp, and the
// weapon ones in p_pspr.cpp). The actions are declared with the original
// games' in core/info_actions.h.
//
#pragma once

#include "core/doomstat.h"
#include "core/tables.h"
#include "play/p_play.h"

#include <cstddef>

namespace engine {

// Degrees (fixed point) as an angle.
angle_t FixedToAngle(fixed_t a);

// Hitscan spread: a random angle within +/- `spread` degrees (fixed
// point), and the same as a vertical slope.
int P_RandomHitscanAngle(fixed_t spread);
int P_RandomHitscanSlope(fixed_t spread);

// Whether t2 is within t1's `fov` (an angle, centred on where t1 faces).
bool P_CheckFov(mobj_t* t1, mobj_t* t2, angle_t fov);
// Whether the actor's target is closer than `range` and in sight (and not
// a friend).
bool P_CheckRange(mobj_t* actor, fixed_t range);
// Whether the actor's target is in its melee reach (its melee range).
bool P_CheckMeleeRange(mobj_t* actor);

// Turns a missile towards *seekTarget: at most `turnMax` once off by more
// than `thresh`; seekcenter: aims at its middle. False (and the target
// forgotten if it died) when there is nothing to seek.
bool P_SeekerMissile(mobj_t* actor, mobj_t** seekTarget, angle_t thresh, angle_t turnMax,
                     bool seekcenter);
// A thing for `mo` to seek within `distance` blocks and `fov` (0: all
// around), nearest blocks first; null if none.
mobj_t* P_RoughTargetSearch(mobj_t* mo, angle_t fov, int distance);

// The arch-vile's raising of a corpse it walks into, as any thing's: true
// if it raised one (the actor going to `healstate` with `healsound`).
bool P_HealCorpse(mobj_t* actor, int radius, statenum_t healstate, int healsound);

} // namespace engine
