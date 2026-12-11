// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's moving surfaces and forces, for Boom maps (P_Rules().boom):
// scrolling walls, floors and ceilings (and conveyors carrying what is on
// them), floor friction (ice and mud), and wind, currents and point
// pushers and pullers. As in Boom 2.02 (TeamTNT, 1998) and PrBoom+'s
// complevel 9, but a thing is on a sector when its centre is (Boom also
// counts the sectors under its edges).
//
#include "play/p_scroll.h"
#include "core/per_game.h"

#include "core/tables.h"
#include "core/z_zone.h"
#include "play/p_local.h"
#include "play/p_mbf.h"
#include "render/r_state.h"
#include "play/p_rules.h"

#include <cstdlib>
#include <cstring>

namespace engine {

namespace {

constexpr int SCROLL_SHIFT = 5;
constexpr fixed_t CARRYFACTOR = static_cast<fixed_t>(FRACUNIT * 0.09375);
constexpr int PUSH_FACTOR = 7;
constexpr int MORE_FRICTION_MOMENTUM = 15000;

void addScroller(scroll_e type, fixed_t dx, fixed_t dy, int control, int affectee, bool accel)
{
    auto* s = Z_New<scroll_t>(PU_LEVSPEC);
    std::memset(static_cast<void*>(s), 0, sizeof(*s));
    s->thinker.start<scroll_t>();
    s->type = type;
    s->dx = dx;
    s->dy = dy;
    s->accel = accel;
    s->control = control;
    if (control != -1) {
        const sector_t& c = P_Level().sectors[control];
        s->last_height = c.floorheight + c.ceilingheight;
    }
    s->affectee = affectee;
    P_AddThinker(&s->thinker);
}

// A wall scroller moving along line `l`'s direction as the scrolling
// line's (dx, dy) does relative to it.
void addWallScroller(fixed_t dx, fixed_t dy, const line_t* l, int control, bool accel)
{
    fixed_t x = std::abs(l->dx);
    fixed_t y = std::abs(l->dy);
    if (y > x)
        std::swap(x, y);
    const fixed_t d =
        FixedDiv(x, finesine[(tantoangle[FixedDiv(y, x) >> DBITS] + ANG90) >> ANGLETOFINESHIFT]);
    x = -FixedDiv(FixedMul(dy, l->dy) + FixedMul(dx, l->dx), d);
    y = -FixedDiv(FixedMul(dx, l->dy) - FixedMul(dy, l->dx), d);
    addScroller(sc_side, x, y, control, l->sidenum[0], accel);
}

// The things on a sector (by their centre).
template <typename F>
void forThingsIn(sector_t* sec, F f)
{
    for (mobj_t* thing = sec->thinglist; thing;) {
        mobj_t* next = thing->snext;
        f(thing);
        thing = next;
    }
}

void spawnScrollers()
{
    for (int i = 0; i < P_Level().lines.size(); i++) {
        line_t* l = &P_Level().lines[i];
        fixed_t dx = l->dx >> SCROLL_SHIFT;
        fixed_t dy = l->dy >> SCROLL_SHIFT;
        int control = -1;
        bool accel = false;
        int special = l->special;

        if (special >= 245 && special <= 249) {
            // displacement: moves as the line's front sector's heights do
            special += 250 - 245;
            control = static_cast<int>(P_Level().sides[l->sidenum[0]].sector - P_Level().sectors);
        } else if (special >= 214 && special <= 218) {
            // accelerative
            accel = true;
            special += 250 - 214;
            control = static_cast<int>(P_Level().sides[l->sidenum[0]].sector - P_Level().sectors);
        }

        switch (special) {
        case 250: // ceiling
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                addScroller(sc_ceiling, -dx, dy, control, s, accel);
            break;
        case 251: // floor
        case 253: // floor and carry
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                addScroller(sc_floor, -dx, dy, control, s, accel);
            if (special != 253)
                break;
            [[fallthrough]];
        case 252: // carry
            dx = FixedMul(dx, CARRYFACTOR);
            dy = FixedMul(dy, CARRYFACTOR);
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                addScroller(sc_carry, dx, dy, control, s, accel);
            break;
        case 254: // the walls of the lines with the tag, as this one moves
            for (int s = -1; (s = P_FindLineFromLineTag(l, s)) >= 0;)
                if (s != i)
                    addWallScroller(dx, dy, &P_Level().lines[s], control, accel);
            break;
        case 255: { // by the side's offsets
            const int s = l->sidenum[0];
            addScroller(sc_side, -P_Level().sides[s].textureoffset, P_Level().sides[s].rowoffset,
                        -1, s, accel);
            break;
        }
        case 2082: // ID24: left, both sides
            if (l->sidenum[1] != -1)
                addScroller(sc_side, -FRACUNIT, 0, -1, l->sidenum[1], accel);
            [[fallthrough]];
        case 48: // left, the original games'
            addScroller(sc_side, FRACUNIT, 0, -1, l->sidenum[0], accel);
            break;
        case 1024:   // MBF21: by the side's offsets / 8, on the tagged lines
        case 1025:   // displacement
        case 1026: { // accelerative
            if (special > 1024)
                control =
                    static_cast<int>(P_Level().sides[l->sidenum[0]].sector - P_Level().sectors);
            const int s = l->sidenum[0];
            dx = -P_Level().sides[s].textureoffset / 8;
            dy = P_Level().sides[s].rowoffset / 8;
            for (int t = -1; (t = P_FindLineFromLineTag(l, t)) >= 0;)
                if (t != i)
                    addScroller(sc_side, dx, dy, control, P_Level().lines[t].sidenum[0],
                                special == 1026);
            break;
        }
        case 2083: // ID24: right, both sides
            if (l->sidenum[1] != -1)
                addScroller(sc_side, FRACUNIT, 0, -1, l->sidenum[1], accel);
            [[fallthrough]];
        case 85: // right
            addScroller(sc_side, -FRACUNIT, 0, -1, l->sidenum[0], accel);
            break;
        default:
            break;
        }
    }
}

void spawnFriction()
{
    for (sector_t& sec : P_Level().sectors) {
        sec.friction = ORIG_FRICTION;
        sec.movefactor = ORIG_FRICTION_FACTOR;
    }
    for (line_t& l : P_Level().lines) {
        if (l.special != 223)
            continue;
        // The line's length: up to 100 normal, past it icier, below muddier.
        const int length = P_AproxDistance(l.dx, l.dy) >> FRACBITS;
        const int friction = (0x1EB8 * length) / 0x80 + 0xD000;
        const int movefactor = friction > ORIG_FRICTION ? ((0x10092 - friction) * 0x70) / 0x158
                                                        : ((friction - 0xDB34) * 0xA) / 0x80;
        for (int s = -1; (s = P_FindSectorFromLineTag(&l, s)) >= 0;) {
            P_Level().sectors[s].friction = friction;
            P_Level().sectors[s].movefactor = movefactor;
        }
    }
}

void addPusher(pusher_e type, fixed_t x_mag, fixed_t y_mag, mobj_t* source, int affectee)
{
    auto* p = Z_New<pusher_t>(PU_LEVSPEC);
    std::memset(static_cast<void*>(p), 0, sizeof(*p));
    p->thinker.start<pusher_t>();
    p->source = source;
    p->type = type;
    p->x_mag = x_mag >> FRACBITS;
    p->y_mag = y_mag >> FRACBITS;
    p->magnitude = P_AproxDistance(p->x_mag, p->y_mag);
    if (source) {
        p->radius = p->magnitude << (FRACBITS + 1);
        p->x = source->x;
        p->y = source->y;
    }
    p->affectee = affectee;
    P_AddThinker(&p->thinker);
}

void spawnPushers()
{
    for (line_t& l : P_Level().lines) {
        switch (l.special) {
        case 224: // wind
            for (int s = -1; (s = P_FindSectorFromLineTag(&l, s)) >= 0;)
                addPusher(p_wind, l.dx, l.dy, nullptr, s);
            break;
        case 225: // current
            for (int s = -1; (s = P_FindSectorFromLineTag(&l, s)) >= 0;)
                addPusher(p_current, l.dx, l.dy, nullptr, s);
            break;
        case 226: // a push or pull thing in the sector
            for (int s = -1; (s = P_FindSectorFromLineTag(&l, s)) >= 0;)
                if (mobj_t* thing = P_GetPushThing(s))
                    addPusher(p_push, l.dx, l.dy, thing, s);
            break;
        default:
            break;
        }
    }
}

pusher_t* g_pusher; // the point pusher PIT_PushThing works for

bool PIT_PushThing(mobj_t* thing)
{
    if (!thing->player || (thing->flags & (MF_NOCLIP | MF_NOGRAVITY)))
        return true;
    const fixed_t sx = g_pusher->x;
    const fixed_t sy = g_pusher->y;
    // Weaker with distance, none past the radius.
    const fixed_t speed =
        (g_pusher->magnitude - ((P_AproxDistance(thing->x - sx, thing->y - sy) >> FRACBITS) >> 1))
        << (FRACBITS - PUSH_FACTOR - 1);
    if (speed > 0 && P_CheckSight(thing, g_pusher->source)) {
        angle_t pushangle = R_PointToAngle2(thing->x, thing->y, sx, sy);
        if (g_pusher->source->type == MT_PUSH)
            pushangle += ANG180; // away
        pushangle >>= ANGLETOFINESHIFT;
        thing->momx += FixedMul(speed, finecosine[pushangle]);
        thing->momy += FixedMul(speed, finesine[pushangle]);
        thing->intflags |= MIF_SCROLLING;
    }
    return true;
}

} // namespace

void P_SpawnBoomEffects()
{
    spawnScrollers();
    spawnFriction();
    spawnPushers();
}

mobj_t* P_GetPushThing(int s)
{
    for (mobj_t* mo : P_Mobjs())
        if ((mo->type == MT_PUSH || mo->type == MT_PULL) &&
            mo->subsector->sector - P_Level().sectors == s)
            return mo;
    return nullptr;
}

void T_Scroll(scroll_t* s)
{
    fixed_t dx = s->dx;
    fixed_t dy = s->dy;

    if (s->control != -1) {
        // displacement: by how far the control sector's heights moved
        const sector_t& c = P_Level().sectors[s->control];
        const fixed_t height = c.floorheight + c.ceilingheight;
        const fixed_t delta = height - s->last_height;
        s->last_height = height;
        dx = FixedMul(dx, delta);
        dy = FixedMul(dy, delta);
    }
    if (s->accel) {
        s->vdx = dx += s->vdx;
        s->vdy = dy += s->vdy;
    }
    if (!(dx | dy))
        return;

    switch (s->type) {
    case sc_side: {
        side_t& side = P_Level().sides[s->affectee];
        side.textureoffset += dx;
        side.rowoffset += dy;
        break;
    }
    case sc_floor: {
        sector_t& sec = P_Level().sectors[s->affectee];
        sec.floor_xoffs += dx;
        sec.floor_yoffs += dy;
        break;
    }
    case sc_ceiling: {
        sector_t& sec = P_Level().sectors[s->affectee];
        sec.ceiling_xoffs += dx;
        sec.ceiling_yoffs += dy;
        break;
    }
    case sc_carry: {
        sector_t* sec = &P_Level().sectors[s->affectee];
        const fixed_t height = sec->floorheight;
        forThingsIn(sec, [&](mobj_t* thing) {
            // Carried: standing on the floor (or anything that falls).
            if (!(thing->flags & MF_NOCLIP) &&
                !((thing->flags & MF_NOGRAVITY) || thing->z > height)) {
                thing->momx += dx;
                thing->momy += dy;
                thing->intflags |= MIF_SCROLLING;
            }
        });
        break;
    }
    }
}

void T_Pusher(pusher_t* p)
{
    sector_t* sec = &P_Level().sectors[p->affectee];
    if (!(sec->special & PUSH_MASK))
        return; // turned off with the sector's type

    if (p->type == p_push) {
        // Everything in reach of the point source.
        g_pusher = p;
        const fixed_t radius = p->radius;
        const int xl = (p->x - radius - P_Level().bmaporgx - MAXRADIUS) >> MAPBLOCKSHIFT;
        const int xh = (p->x + radius - P_Level().bmaporgx + MAXRADIUS) >> MAPBLOCKSHIFT;
        const int yl = (p->y - radius - P_Level().bmaporgy - MAXRADIUS) >> MAPBLOCKSHIFT;
        const int yh = (p->y + radius - P_Level().bmaporgy + MAXRADIUS) >> MAPBLOCKSHIFT;
        for (int bx = xl; bx <= xh; bx++)
            for (int by = yl; by <= yh; by++)
                P_BlockThingsIterator(bx, by, PIT_PushThing);
        return;
    }

    forThingsIn(sec, [&](mobj_t* thing) {
        if (!thing->player || (thing->flags & (MF_NOGRAVITY | MF_NOCLIP)))
            return;
        int xspeed = 0;
        int yspeed = 0;
        if (p->type == p_wind) {
            // full strength in the air, half on the ground
            if (thing->z > thing->floorz) {
                xspeed = p->x_mag;
                yspeed = p->y_mag;
            } else {
                xspeed = p->x_mag >> 1;
                yspeed = p->y_mag >> 1;
            }
        } else if (thing->z <= sec->floorheight) {
            // a current: on the floor only
            xspeed = p->x_mag;
            yspeed = p->y_mag;
        }
        thing->momx += xspeed << (FRACBITS - PUSH_FACTOR);
        thing->momy += yspeed << (FRACBITS - PUSH_FACTOR);
        thing->intflags |= MIF_SCROLLING;
    });
}

fixed_t P_GetFriction(const mobj_t* mo, int* movefactor)
{
    fixed_t friction = ORIG_FRICTION;
    int factor = ORIG_FRICTION_FACTOR;
    // Boom's friction is the player's only; MBF's monsters slide too.
    const bool feels = mo->player || (P_Rules().mbf && P_Rules().options.monsterFriction);
    if (P_Rules().boom && feels && !(mo->flags & (MF_NOCLIP | MF_NOGRAVITY))) {
        const sector_t* sec = mo->subsector->sector;
        if ((sec->special & FRICTION_MASK) && mo->z <= sec->floorheight) {
            friction = sec->friction;
            factor = sec->movefactor;
        }
    }
    if (movefactor)
        *movefactor = factor;
    return friction;
}

int P_GetMoveFactor(const mobj_t* mo)
{
    int movefactor = ORIG_FRICTION_FACTOR;
    if (P_GetFriction(mo, &movefactor) < ORIG_FRICTION) {
        // On ice, a running start: more thrust the faster it goes already.
        const fixed_t momentum = P_AproxDistance(mo->momx, mo->momy);
        if (momentum > MORE_FRICTION_MOMENTUM << 2)
            movefactor <<= 3;
        else if (momentum > MORE_FRICTION_MOMENTUM << 1)
            movefactor <<= 2;
        else if (momentum > MORE_FRICTION_MOMENTUM)
            movefactor <<= 1;
    }
    return movefactor;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_pusher);

} // namespace engine
