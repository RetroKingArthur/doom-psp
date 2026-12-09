// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's moving surfaces and forces (p_scroll.cpp), for Boom maps
// (P_Level().boom; see p_spec.h): scrollers, conveyors, friction, wind,
// currents and point pushers.
//
#pragma once

#include "play/p_play.h"

namespace engine {

// The original games' friction, and how much a step pushes (as Boom
// names them).
constexpr fixed_t ORIG_FRICTION = 0xE800;
constexpr int ORIG_FRICTION_FACTOR = 2048;

enum scroll_e
{
    sc_side,
    sc_floor,
    sc_ceiling,
    sc_carry, // conveyor: moves what is on the floor
};

struct scroll_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Scroll;
    thinker_t thinker;
    fixed_t dx, dy;      // per tic
    int affectee;        // side or sector number
    int control;         // sector whose heights drive it, or -1
    fixed_t last_height; // the control sector's, last tic
    fixed_t vdx, vdy;    // accelerative ones' speed
    int accel;
    scroll_e type;
};

enum pusher_e
{
    p_push,    // a point source (MT_PUSH away, MT_PULL towards)
    p_wind,    // the whole sector, more in the air
    p_current, // the whole sector, on the floor
};

struct pusher_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Pusher;
    thinker_t thinker;
    pusher_e type;
    mobj_t* source; // p_push's thing
    int x_mag, y_mag;
    int magnitude;
    int radius;
    fixed_t x, y; // p_push's position
    int affectee; // sector number
};

// At level start, for a Boom map: the scrollers, sector friction and
// pushers its lines make.
void P_SpawnBoomEffects();

void T_Scroll(scroll_t* s);
void T_Pusher(pusher_t* p);

// The push or pull thing in a sector, or null.
mobj_t* P_GetPushThing(int sector);

// The friction a thing moves with (ORIG_FRICTION but for a player on a
// Boom friction sector's floor), and its step factor.
fixed_t P_GetFriction(const mobj_t* mo, int* movefactor);
// A player's step factor (ORIG_FRICTION_FACTOR off friction sectors;
// more on ice the faster it moves already).
int P_GetMoveFactor(const mobj_t* mo);

} // namespace engine
