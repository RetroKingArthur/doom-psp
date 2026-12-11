// SPDX-License-Identifier: GPL-2.0-or-later
//
// By whose rules the game is played: the original's, Boom's, MBF's or
// MBF21's. What a mod asks for is read, and decided, here alone; the game
// asks P_Rules().
//
#pragma once

#include "core/doomstat.h"

#include <cstddef>

namespace engine {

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

struct Rules
{
    // This level uses Boom's features (line specials past the original
    // games', generalized sector types), or the game is MBF21's: played by
    // Boom's rules (see p_spec.h). Decided as each level loads, by the map
    // alone, so demos and network games agree.
    bool boom = false;

    // MBF's thing flags act: friendly monsters (and players counted as
    // friends), bouncing and touchy things, monsters remembering their last
    // enemy. On for MBF21 games, a WAD with MBF's OPTIONS lump or COMPLVL,
    // or a patch giving things those flags; otherwise the bits are cleared
    // at spawn (the original games left them unused) and play is the
    // original's.
    bool mbf = false;

    // MBF21's rules (its map features: sector instant death, monster-killing
    // floors, line flags for land monsters and players, its scrollers,
    // walk-over generalized crushers, its weapon switching): a WAD's COMPLVL
    // lump says mbf21 (or id24), or a patch says "Doom version = 2021".
    bool mbf21 = false;

    // With `mbf` on: its behaviour switches.
    MbfOptions options;
};

namespace rules_internal {
extern Rules g_rules; // p_rules.cpp's; read it through P_Rules()
} // namespace rules_internal

inline const Rules& P_Rules()
{
    return rules_internal::g_rules;
}

// The game's rules, once its WADs and patches are loaded.
void P_DecideGameRules();
// A level's, once its lines and sectors are loaded: whether the map uses
// Boom's features.
void P_DecideLevelRules(bool usesBoom);

// Whether the game plays this original executable's quirks (see
// D_GameVersion): not in Boom's or MBF's games, which have their ports'
// behaviour.
bool P_PlaysVersion(GameVersion version);

// Applies an OPTIONS lump's lines ("name value", MBF's names); unknown
// names are left alone.
void P_ReadMbfOptions(const char* text, std::size_t length, MbfOptions& options);

} // namespace engine
