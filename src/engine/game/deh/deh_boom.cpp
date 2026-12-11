// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's and MBF's additions: flags of things by name, MBF's actions. (The
// sections of Boom's BEX, [STRINGS] and the like, are the reader's.)
//
#include "game/deh/deh_fields.h"

#include "core/info_actions.h"
#include "play/p_mobj.h"

namespace engine::deh {

namespace {

const NamedFlag kBits[] = {
    {"TRANSLUCENT", 1u << 31}, // Boom: drawn as the shadow is
    {"TOUCHY", 1u << 28},      // MBF's (their behaviour: see p_*)
    {"BOUNCES", 1u << 29},
    {"FRIEND", 1u << 30},
};

#define A(name) {#name, actionf_t(A_##name)}
const NamedAction kActions[] = {
    A(Detonate),
    A(Mushroom),
    A(Die),
    {"Spawn", actionf_t(A_Spawn), Means::Number, Means::Thing},
    A(Turn),
    A(Face),
    A(Scratch),
    A(PlaySound),
    {"RandomJump", actionf_t(A_RandomJump), Means::Number, Means::Frame},
    A(LineEffect),
    A(BetaSkullAttack),
    A(Stop),
};
#undef A

} // namespace

const List<NamedFlag> kBoomThingBits = kBits;

const Standard kBoom = {"Boom and MBF", {}, {}, {}, {}, kActions};

} // namespace engine::deh
