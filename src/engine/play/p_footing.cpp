// SPDX-License-Identifier: GPL-2.0-or-later
//
// MBF's and MBF21's care in walking: monsters stay on their target's lift,
// out from under crushers and back from drops, and keep their distance.
//
#include "play/p_monster.h"

#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/m_bbox.h"
#include "core/m_random.h"
#include "core/per_game.h"
#include "play/p_local.h"
#include "play/p_rules.h"
#include "render/r_state.h"

namespace engine {

// Whether a thing stands on a lift (its friends then follow closely).
static bool onLift(const mobj_t* actor)
{
    sector_t* sec = actor->subsector->sector;
    if (P_FloorData(sec) && static_cast<thinker_t*>(P_FloorData(sec))->kind == ThinkerKind::Plat)
        return true;
    if (!sec->tag)
        return false;
    for (const line_t& l : P_Level().lines) {
        if (l.tag != sec->tag)
            continue;
        switch (l.special) {
        case 10:
        case 14:
        case 15:
        case 20:
        case 21:
        case 22:
        case 47:
        case 53:
        case 62:
        case 66:
        case 67:
        case 68:
        case 87:
        case 88:
        case 95:
        case 120:
        case 121:
        case 122:
        case 123:
        case 143:
        case 162:
        case 163:
        case 181:
        case 182:
        case 144:
        case 148:
        case 149:
        case 211:
        case 227:
        case 228:
        case 231:
        case 232:
        case 235:
        case 236:
            return true;
        default:
            break;
        }
    }
    return false;
}

// Whether a crushing ceiling over the thing's sector is coming down (-1)
// or going up (1).
static int underDamage(const mobj_t* actor)
{
    sector_t* sec = actor->subsector->sector;
    const auto* th = static_cast<const thinker_t*>(P_CeilingData(sec));
    if (th && th->kind == ThinkerKind::Ceiling)
        return reinterpret_cast<const ceiling_t*>(th)->direction;
    return 0;
}

boolean P_Step(mobj_t* actor)
{
    if (!P_Rules().mbf)
        return P_Move(actor);
    const MbfOptions& opt = P_Rules().options;
    mobj_t* target = actor->target;
    const bool stayOnLift = !opt.compStaylift && target && target->health > 0 &&
                            target->subsector->sector->tag == actor->subsector->sector->tag &&
                            onLift(actor);
    const int wasUnder = opt.avoidHazards ? underDamage(actor) : 0;
    if (!P_Move(actor))
        return false;
    if (stayOnLift && P_Random() < 230 && !onLift(actor)) {
        actor->movedir = DI_NODIR;
        return true;
    }
    // Stepped under a crusher: back out (always if it is coming down).
    if (opt.avoidHazards && !wasUnder) {
        const int under = underDamage(actor);
        if (under && (under < 0 || P_Random() < 200))
            actor->movedir = DI_NODIR;
    }
    return true;
}

// MBF21: the way away from the drops at the monster's edges (zero if
// none).
static fixed_t g_dropoffDx;
static fixed_t g_dropoffDy;
static fixed_t g_dropoffFloor;
static fixed_t g_dropoffBox[4];

static boolean PIT_AvoidDropoff(line_t* line)
{
    if (line->backsector && g_dropoffBox[BOXRIGHT] > line->bbox[BOXLEFT] &&
        g_dropoffBox[BOXLEFT] < line->bbox[BOXRIGHT] &&
        g_dropoffBox[BOXTOP] > line->bbox[BOXBOTTOM] &&
        g_dropoffBox[BOXBOTTOM] < line->bbox[BOXTOP] && P_BoxOnLineSide(g_dropoffBox, line) == -1) {
        const fixed_t front = line->frontsector->floorheight;
        const fixed_t back = line->backsector->floorheight;
        angle_t angle;
        if (back == g_dropoffFloor && front < g_dropoffFloor - FRACUNIT * 24)
            angle = R_PointToAngle2(0, 0, line->dx, line->dy); // front side drops off
        else if (front == g_dropoffFloor && back < g_dropoffFloor - FRACUNIT * 24)
            angle = R_PointToAngle2(line->dx, line->dy, 0, 0); // back side drops off
        else
            return true;
        g_dropoffDx -= finesine[angle >> ANGLETOFINESHIFT] * 32;
        g_dropoffDy += finecosine[angle >> ANGLETOFINESHIFT] * 32;
    }
    return true;
}

static bool avoidDropoff(mobj_t* actor)
{
    g_dropoffBox[BOXTOP] = actor->y + actor->radius;
    g_dropoffBox[BOXBOTTOM] = actor->y - actor->radius;
    g_dropoffBox[BOXRIGHT] = actor->x + actor->radius;
    g_dropoffBox[BOXLEFT] = actor->x - actor->radius;
    const int yh = (g_dropoffBox[BOXTOP] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    const int yl = (g_dropoffBox[BOXBOTTOM] - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    const int xh = (g_dropoffBox[BOXRIGHT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    const int xl = (g_dropoffBox[BOXLEFT] - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    g_dropoffFloor = actor->z;
    g_dropoffDx = g_dropoffDy = 0;
    R_NewValidCount();
    for (int bx = xl; bx <= xh; bx++)
        for (int by = yl; by <= yh; by++)
            P_BlockLinesIterator(bx, by, PIT_AvoidDropoff);
    return (g_dropoffDx | g_dropoffDy) != 0;
}

void P_AdjustChase(mobj_t* actor, fixed_t& deltax, fixed_t& deltay)
{
    actor->strafecount = 0;
    const MbfOptions& opt = P_Rules().options;
    // MBF21: a monster standing at a drop it could fall from steps away
    // from it first.
    if (P_Rules().mbf21 && actor->floorz - actor->dropoffz > FRACUNIT * 24 &&
        actor->z <= actor->floorz && !(actor->flags & (MF_DROPOFF | MF_FLOAT)) &&
        avoidDropoff(actor)) {
        deltax = g_dropoffDx;
        deltay = g_dropoffDy;
        actor->movecount = 1;
    }
    mobj_t* target = actor->target;
    const fixed_t dist = P_AproxDistance(deltax, deltay);
    if (actor->flags & target->flags & MF_FRIEND) {
        // A friend keeps its distance from its leader, unless the leader
        // rides a lift (or it is under a crusher).
        if (opt.friendDistance << FRACBITS > dist && !onLift(target) && !underDamage(actor)) {
            deltax = -deltax;
            deltay = -deltay;
        }
    } else if (target->health > 0 && (actor->flags ^ target->flags) & MF_FRIEND &&
               opt.monsterBacking && actor->info->missilestate && actor->type != MT_SKULL &&
               ((!target->info->missilestate && dist < target->info->meleerange * 2) ||
                (target->player && dist < target->info->meleerange * 3 &&
                 (weaponinfo[target->player->readyweapon].flags & WPF_FLEEMELEE)))) {
        // A ranged monster backs off from a melee attacker, facing it.
        actor->strafecount = P_Random() & 15;
        deltax = -deltax;
        deltay = -deltay;
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_dropoffDx, g_dropoffDy, g_dropoffBox, g_dropoffFloor);

} // namespace engine
