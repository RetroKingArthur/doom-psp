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

// Whether the game is played by MBF21's rules (its map features: sector
// instant death, monster-killing floors, line flags for land monsters and
// players, its scrollers, walk-over generalized crushers, its weapon
// switching): a WAD's COMPLVL lump says mbf21 (or id24), or a patch
// says "Doom version = 2021". Set once the WADs and patches are loaded.
bool P_Mbf21Game();
void P_SetMbf21Game(bool on);

// Whether MBF's thing flags act: friendly monsters (and players counted as
// friends), bouncing and touchy things, monsters remembering their last
// enemy. On for MBF21 games, a WAD with MBF's OPTIONS lump, or a patch
// giving things those flags; otherwise the bits are cleared at spawn (the
// original games left them unused) and play is the original's.
bool P_MbfFeatures();

// Whether the game plays this original executable's quirks (see
// D_GameVersion): not in Boom's or MBF's games, which have their ports'
// behaviour.
bool P_PlaysVersion(GameVersion version);
void P_SetMbfFeatures(bool on);

// MBF's behaviour switches (with MBF's features on): each version's
// defaults (MBF21's, or MBF's: pursuit differs), which a WAD's OPTIONS
// lump may change ("name value" lines, MBF's names).
struct MbfOptions
{
    bool monstersRemember = true;  // back to the last enemy once the target dies
    bool monsterInfighting = true; // monsters fight monsters that hurt them
    bool monsterBacking = false;   // ranged monsters back off from melee
    bool avoidHazards = true;      // monsters keep out from under crushers
    bool monsterFriction = true;   // ice and mud move monsters too
    bool helpFriends = false;      // monsters join their side's fights
    int friendDistance = 128;      // how far friends keep from their leader
    bool compPursuit = true;       // MBF21: keep the target while it lives
    bool compStaylift = false;     // true: monsters leave lifts their target rides
    bool compDoorstuck = false;    // true: monsters stuck in door tracks
    bool compFalloff = false;      // true: things do not tip off ledges (MBF's torque)
};
const MbfOptions& P_MbfOptions();
void P_SetMbfOptions(const MbfOptions& options);
// Applies an OPTIONS lump's lines; unknown names are left alone.
void P_ReadMbfOptions(const char* text, std::size_t length, MbfOptions& options);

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
