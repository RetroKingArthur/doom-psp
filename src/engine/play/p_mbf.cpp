// SPDX-License-Identifier: GPL-2.0-or-later
//
// MBF's and MBF21's thing actions (code pointers a DEHACKED patch can give
// frames), and the helpers they share. MBF's take their parameters from a
// frame's misc1/misc2 (Unknown 1/2), MBF21's from its Args1-8. As MBF
// (Lee Killough, 1998) and the MBF21 specification (dsda-doom's
// implementation) define them.
//
#include "play/p_level.h"
#include "core/per_game.h"
#include "play/p_mbf.h"

#include "core/info_actions.h"
#include "core/m_random.h"
#include "core/sounds.h"
#include "game/g_session.h"
#include "play/p_local.h"
#include "render/r_main.h"
#include "sound/s_sound.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <cstdlib>

namespace engine {

//
// Helpers
//

namespace {
constexpr angle_t ANG1 = ANG45 / 45;
bool g_mbf21 = false;
bool g_mbfFeatures = false;
} // namespace

bool P_Mbf21Game()
{
    return g_mbf21;
}

bool P_MbfFeatures()
{
    return g_mbfFeatures;
}

bool P_PlaysVersion(GameVersion version)
{
    return !g_mbfFeatures && !P_Level().boom && D_GameVersion() == version;
}

void P_SetMbfFeatures(bool on)
{
    g_mbfFeatures = on;
}

namespace {
MbfOptions g_options;
} // namespace

const MbfOptions& P_MbfOptions()
{
    return g_options;
}

void P_SetMbfOptions(const MbfOptions& options)
{
    g_options = options;
}

void P_ReadMbfOptions(const char* text, std::size_t length, MbfOptions& options)
{
    std::size_t pos = 0;
    while (pos < length) {
        std::size_t end = pos;
        while (end < length && text[end] != '\n')
            ++end;
        std::string line(text + pos, end - pos);
        pos = end + 1;
        if (const std::size_t hash = line.find('#'); hash != std::string::npos)
            line.erase(hash);
        // "name value"
        std::size_t a = line.find_first_not_of(" \t\r");
        if (a == std::string::npos)
            continue;
        const std::size_t b = line.find_first_of(" \t", a);
        if (b == std::string::npos)
            continue;
        const std::string key = line.substr(a, b - a);
        char* endp = nullptr;
        const long parsed = std::strtol(line.c_str() + b, &endp, 10);
        if (endp == line.c_str() + b)
            continue;
        const auto value = static_cast<int>(parsed);
        const bool on = value != 0;
        if (key == "monsters_remember")
            options.monstersRemember = on;
        else if (key == "monster_infighting")
            options.monsterInfighting = on;
        else if (key == "monster_backing")
            options.monsterBacking = on;
        else if (key == "monster_avoid_hazards")
            options.avoidHazards = on;
        else if (key == "monster_friction")
            options.monsterFriction = on;
        else if (key == "help_friends")
            options.helpFriends = on;
        else if (key == "friend_distance")
            options.friendDistance = value;
        else if (key == "comp_pursuit")
            options.compPursuit = on;
        else if (key == "comp_staylift")
            options.compStaylift = on;
        else if (key == "comp_doorstuck")
            options.compDoorstuck = on;
        else if (key == "comp_falloff")
            options.compFalloff = on;
    }
}

void P_SetMbf21Game(bool on)
{
    g_mbf21 = on;
}

angle_t FixedToAngle(fixed_t a)
{
    return static_cast<angle_t>(
        (static_cast<std::uint64_t>(static_cast<std::uint32_t>(a)) * ANG1) >> FRACBITS);
}

namespace {

fixed_t angleToSlope(int a)
{
    if (a > static_cast<int>(ANG90))
        return finetangent[0];
    if (-a > static_cast<int>(ANG90))
        return finetangent[FINEANGLES / 2 - 1];
    return finetangent[(ANG90 - static_cast<angle_t>(a)) >> ANGLETOFINESHIFT];
}

// Degrees (fixed point) as a vertical slope.
fixed_t degToSlope(fixed_t a)
{
    if (a >= 0)
        return angleToSlope(static_cast<int>(FixedToAngle(a)));
    return angleToSlope(-static_cast<int>(FixedToAngle(-a)));
}

// Degrees (fixed point) relative to an angle, as Eternity and dsda-doom
// turn them.
angle_t degreesToAngle(long degrees)
{
    return static_cast<angle_t>((static_cast<std::int64_t>(degrees) << 16) / 360);
}

} // namespace

int P_RandomHitscanAngle(fixed_t spread)
{
    const std::int64_t spreadBam = spread < 0 ? FixedToAngle(-spread) : FixedToAngle(spread);
    const int t = P_Random();
    return static_cast<int>((spreadBam * (t - P_Random())) / 255);
}

int P_RandomHitscanSlope(fixed_t spread)
{
    return angleToSlope(P_RandomHitscanAngle(spread));
}

bool P_CheckFov(mobj_t* t1, mobj_t* t2, angle_t fov)
{
    const angle_t angle = R_PointToAngle2(t1->x, t1->y, t2->x, t2->y);
    const angle_t minang = t1->angle - fov / 2;
    const angle_t maxang = t1->angle + fov / 2;
    return minang > maxang ? angle >= minang || angle <= maxang
                           : angle >= minang && angle <= maxang;
}

bool P_CheckRange(mobj_t* actor, fixed_t range)
{
    mobj_t* pl = actor->target;
    return pl && !(actor->flags & pl->flags & MF_FRIEND) &&
           P_AproxDistance(pl->x - actor->x, pl->y - actor->y) < range &&
           P_CheckSight(actor, actor->target);
}

namespace {

// Whether `source` turns towards `target` clockwise (0) or not (1), and
// by how much.
int faceMobj(const mobj_t* source, const mobj_t* target, angle_t* delta)
{
    const angle_t angle1 = source->angle;
    const angle_t angle2 = R_PointToAngle2(source->x, source->y, target->x, target->y);
    if (angle2 > angle1) {
        const angle_t diff = angle2 - angle1;
        if (diff > ANG180) {
            *delta = 0xffffffffu - diff;
            return 0;
        }
        *delta = diff;
        return 1;
    }
    const angle_t diff = angle1 - angle2;
    if (diff > ANG180) {
        *delta = 0xffffffffu - diff;
        return 1;
    }
    *delta = diff;
    return 0;
}

} // namespace

bool P_SeekerMissile(mobj_t* actor, mobj_t** seekTarget, angle_t thresh, angle_t turnMax,
                     bool seekcenter)
{
    mobj_t* target = *seekTarget;
    if (!target)
        return false;
    if (!(target->flags & MF_SHOOTABLE)) {
        *seekTarget = nullptr; // dead
        return false;
    }
    angle_t delta = 0;
    const int dir = faceMobj(actor, target, &delta);
    if (delta > thresh) {
        delta >>= 1;
        if (delta > turnMax)
            delta = turnMax;
    }
    if (dir)
        actor->angle += delta;
    else
        actor->angle -= delta;
    const angle_t angle = actor->angle >> ANGLETOFINESHIFT;
    actor->momx = FixedMul(actor->info->speed, finecosine[angle]);
    actor->momy = FixedMul(actor->info->speed, finesine[angle]);
    if (actor->z + actor->height < target->z || target->z + target->height < actor->z ||
        seekcenter) {
        int dist = P_AproxDistance(target->x - actor->x, target->y - actor->y);
        dist = actor->info->speed ? dist / actor->info->speed : 1;
        if (dist < 1)
            dist = 1;
        actor->momz = (target->z + (seekcenter ? target->height / 2 : 0) - actor->z) / dist;
    }
    return true;
}

namespace {

// A shootable thing in a blockmap block that `mo` may seek (not on its
// side, in its view cone).
mobj_t* roughBlockCheck(mobj_t* mo, int index, angle_t fov)
{
    for (mobj_t* link = blocklinks[index]; link; link = link->bnext) {
        if (!(link->flags & MF_SHOOTABLE) || link == mo->target)
            continue;
        // Its shooter's allies: only the one its shooter fights.
        if (mo->target && !((link->flags ^ mo->target->flags) & MF_FRIEND) &&
            mo->target->target != link &&
            !(G_Session().deathmatch && link->player && mo->target->player))
            continue;
        if (fov > 0 && !P_CheckFov(mo, link, fov))
            continue;
        if (!P_CheckSight(mo, link))
            continue;
        return link;
    }
    return nullptr;
}

} // namespace

mobj_t* P_RoughTargetSearch(mobj_t* mo, angle_t fov, int distance)
{
    // In rings of blocks around the thing's, nearest first.
    const int startX = (mo->x - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
    const int startY = (mo->y - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
    auto inMap = [](int x, int y) { return x >= 0 && x < bmapwidth && y >= 0 && y < bmapheight; };
    if (inMap(startX, startY))
        if (mobj_t* target = roughBlockCheck(mo, startY * bmapwidth + startX, fov))
            return target;
    for (int count = 1; count <= distance; count++) {
        for (int y = startY - count; y <= startY + count; ++y)
            for (int x = startX - count; x <= startX + count; ++x) {
                const bool ring = y == startY - count || y == startY + count ||
                                  x == startX - count || x == startX + count;
                if (!ring || !inMap(x, y))
                    continue;
                if (mobj_t* target = roughBlockCheck(mo, y * bmapwidth + x, fov))
                    return target;
            }
    }
    return nullptr;
}

//
// MBF's actions (misc1 = Unknown 1, misc2 = Unknown 2)
//

// A rain of the mancubus's fireballs, up from where it bursts.
void A_Mushroom(mobj_t* actor)
{
    const fixed_t misc1 = actor->state->misc1 ? actor->state->misc1 : FRACUNIT * 4;
    const fixed_t misc2 = actor->state->misc2 ? actor->state->misc2 : FRACUNIT / 2;
    const int n = actor->info->damage;

    A_Explode(actor);
    for (int i = -n; i <= n; i += 8)
        for (int j = -n; j <= n; j += 8) {
            mobj_t target = *actor;
            target.x += i << FRACBITS;
            target.y += j << FRACBITS;
            target.z += P_AproxDistance(i, j) * misc1;
            mobj_t* mo = P_SpawnMissile(actor, &target, MT_FATSHOT);
            mo->momx = FixedMul(mo->momx, misc2);
            mo->momy = FixedMul(mo->momy, misc2);
            mo->momz = FixedMul(mo->momz, misc2);
            mo->flags &= ~MF_NOGRAVITY;
        }
}

// Thing misc1 (its number) misc2 units up.
void A_Spawn(mobj_t* mo)
{
    if (!mo->state->misc1)
        return;
    mobj_t* newmobj = P_SpawnMobj(mo->x, mo->y, (mo->state->misc2 << FRACBITS) + mo->z,
                                  static_cast<mobjtype_t>(mo->state->misc1 - 1));
    newmobj->flags = (newmobj->flags & ~MF_FRIEND) | (mo->flags & MF_FRIEND);
    P_ThingsChanged();
}

// Turn by misc1 degrees.
void A_Turn(mobj_t* mo)
{
    mo->angle += static_cast<angle_t>((static_cast<std::uint64_t>(mo->state->misc1) << 32) / 360);
}

// Face misc1 degrees.
void A_Face(mobj_t* mo)
{
    mo->angle = static_cast<angle_t>((static_cast<std::uint64_t>(mo->state->misc1) << 32) / 360);
}

// Melee for misc1 damage, with sound misc2.
void A_Scratch(mobj_t* mo)
{
    if (!mo->target)
        return;
    A_FaceTarget(mo);
    if (!P_CheckMeleeRange(mo))
        return;
    if (mo->state->misc2)
        S_StartSound(mo, static_cast<int>(mo->state->misc2));
    P_DamageMobj(mo->target, mo, mo, static_cast<int>(mo->state->misc1));
}

// Sound misc1; misc2: everywhere at full volume.
void A_PlaySound(mobj_t* mo)
{
    S_StartSound(mo->state->misc2 ? nullptr : mo, static_cast<int>(mo->state->misc1));
}

// To frame misc1 with chance misc2 of 256.
void A_RandomJump(mobj_t* mo)
{
    if (P_Random() < mo->state->misc2)
        P_SetMobjState(mo, static_cast<statenum_t>(mo->state->misc1));
}

// Line special misc1 with tag misc2, as if the thing used or crossed a
// line, once.
void A_LineEffect(mobj_t* mo)
{
    if (mo->intflags & MIF_LINEDONE)
        return;
    if (P_Level().lines.size() == 0)
        return;
    line_t junk = P_Level().lines[0];
    junk.special = static_cast<short>(mo->state->misc1);
    if (!junk.special)
        return;
    junk.tag = static_cast<short>(mo->state->misc2);
    // As a player with health, so that the line acts for it.
    static player_t player;
    PER_GAME(player);
    player_t* const oldplayer = mo->player;
    mo->player = &player;
    P_ThingsChanged();
    player.health = 100;
    if (!P_UseSpecialLine(mo, &junk, 0))
        P_CrossSpecialLinePtr(&junk, 0, mo);
    if (!junk.special)
        mo->intflags |= MIF_LINEDONE;
    mo->player = oldplayer;
    P_ThingsChanged();
}

void A_Die(mobj_t* actor)
{
    P_DamageMobj(actor, nullptr, nullptr, actor->health);
}

// An explosion of its missile damage.
void A_Detonate(mobj_t* mo)
{
    P_RadiusAttackFull(mo, mo->target, mo->info->damage, mo->info->damage);
}

void A_Stop(mobj_t* actor)
{
    actor->momx = actor->momy = actor->momz = 0;
}

// The beta's lost soul: a bite, without flying.
void A_BetaSkullAttack(mobj_t* actor)
{
    if (!actor->target || actor->target->type == MT_SKULL)
        return;
    S_StartSound(actor, actor->info->attacksound);
    A_FaceTarget(actor);
    const int damage = (P_Random() % 8 + 1) * actor->info->damage;
    P_DamageMobj(actor->target, actor, actor, damage);
}

//
// MBF21's actions (Args1-8)
//

namespace {
long arg(const mobj_t* mo, int i)
{
    return mo->state->args[i];
}
} // namespace

void A_SpawnObject(mobj_t* actor)
{
    if (!arg(actor, 0))
        return;
    const auto type = static_cast<mobjtype_t>(arg(actor, 0) - 1);
    const angle_t an = actor->angle + degreesToAngle(arg(actor, 1));
    const fixed_t ofsX = arg(actor, 2);
    const fixed_t ofsY = arg(actor, 3);
    const fixed_t ofsZ = arg(actor, 4);
    const fixed_t velX = arg(actor, 5);
    const fixed_t velY = arg(actor, 6);
    const fixed_t velZ = arg(actor, 7);
    const angle_t fan = an >> ANGLETOFINESHIFT;
    const fixed_t dx = FixedMul(ofsX, finecosine[fan]) - FixedMul(ofsY, finesine[fan]);
    const fixed_t dy = FixedMul(ofsX, finesine[fan]) + FixedMul(ofsY, finecosine[fan]);

    mobj_t* mo = P_SpawnMobj(actor->x + dx, actor->y + dy, actor->z + ofsZ, type);
    mo->angle = an;
    mo->momx = FixedMul(velX, finecosine[fan]) - FixedMul(velY, finesine[fan]);
    mo->momy = FixedMul(velX, finesine[fan]) + FixedMul(velY, finecosine[fan]);
    mo->momz = velZ;

    // A missile's owner and seek target: a missile's own, or the spawner
    // and its target.
    if (mo->info->flags & (MF_MISSILE | MF_BOUNCES)) {
        if (actor->info->flags & (MF_MISSILE | MF_BOUNCES)) {
            mo->target = actor->target;
            mo->tracer = actor->tracer;
        } else {
            mo->target = actor;
            mo->tracer = actor->target;
        }
    }
}

void A_MonsterProjectile(mobj_t* actor)
{
    if (!actor->target || !arg(actor, 0))
        return;
    A_FaceTarget(actor);
    mobj_t* mo = P_SpawnMissile(actor, actor->target, static_cast<mobjtype_t>(arg(actor, 0) - 1));
    if (!mo)
        return;
    mo->angle += degreesToAngle(arg(actor, 1));
    angle_t an = mo->angle >> ANGLETOFINESHIFT;
    mo->momx = FixedMul(mo->info->speed, finecosine[an]);
    mo->momy = FixedMul(mo->info->speed, finesine[an]);
    mo->momz += FixedMul(mo->info->speed, degToSlope(arg(actor, 2)));
    an = (actor->angle - ANG90) >> ANGLETOFINESHIFT;
    mo->x += FixedMul(arg(actor, 3), finecosine[an]);
    mo->y += FixedMul(arg(actor, 3), finesine[an]);
    mo->z += arg(actor, 4);
    mo->tracer = actor->target;
}

void A_MonsterBulletAttack(mobj_t* actor)
{
    if (!actor->target)
        return;
    const fixed_t hspread = arg(actor, 0);
    const fixed_t vspread = arg(actor, 1);
    const long numbullets = arg(actor, 2);
    const long damagebase = arg(actor, 3);
    const long damagemod = arg(actor, 4);
    A_FaceTarget(actor);
    S_StartSound(actor, actor->info->attacksound);
    const fixed_t aimslope = P_AimLineAttack(actor, actor->angle, MISSILERANGE);
    for (long i = 0; i < numbullets; i++) {
        const int damage =
            static_cast<int>((P_Random() % (damagemod > 0 ? damagemod : 1) + 1) * damagebase);
        const angle_t angle = actor->angle + static_cast<angle_t>(P_RandomHitscanAngle(hspread));
        const fixed_t slope = aimslope + P_RandomHitscanSlope(vspread);
        P_LineAttack(actor, angle, MISSILERANGE, slope, damage);
    }
}

void A_MonsterMeleeAttack(mobj_t* actor)
{
    if (!actor->target)
        return;
    const long damagebase = arg(actor, 0);
    const long damagemod = arg(actor, 1);
    const long hitsound = arg(actor, 2);
    fixed_t range = arg(actor, 3);
    if (range == 0)
        range = actor->info->meleerange;
    range += actor->target->info->radius - 20 * FRACUNIT;
    A_FaceTarget(actor);
    if (!P_CheckRange(actor, range))
        return;
    S_StartSound(actor, static_cast<int>(hitsound));
    const int damage =
        static_cast<int>((P_Random() % (damagemod > 0 ? damagemod : 1) + 1) * damagebase);
    P_DamageMobj(actor->target, actor, actor, damage);
}

void A_RadiusDamage(mobj_t* actor)
{
    P_RadiusAttackFull(actor, actor->target, static_cast<int>(arg(actor, 0)),
                       static_cast<int>(arg(actor, 1)));
}

void A_NoiseAlert(mobj_t* actor)
{
    if (actor->target)
        P_NoiseAlert(actor->target, actor);
}

void A_HealChase(mobj_t* actor)
{
    if (!P_HealCorpse(actor, actor->info->radius, static_cast<statenum_t>(arg(actor, 0)),
                      static_cast<int>(arg(actor, 1))))
        A_Chase(actor);
}

void A_SeekTracer(mobj_t* actor)
{
    P_SeekerMissile(actor, &actor->tracer, FixedToAngle(arg(actor, 0)), FixedToAngle(arg(actor, 1)),
                    true);
}

void A_FindTracer(mobj_t* actor)
{
    if (actor->tracer)
        return;
    actor->tracer =
        P_RoughTargetSearch(actor, FixedToAngle(arg(actor, 0)), static_cast<int>(arg(actor, 1)));
}

void A_ClearTracer(mobj_t* actor)
{
    actor->tracer = nullptr;
}

void A_JumpIfHealthBelow(mobj_t* actor)
{
    if (actor->health < arg(actor, 1))
        P_SetMobjState(actor, static_cast<statenum_t>(arg(actor, 0)));
}

namespace {
void jumpIfInSight(mobj_t* actor, mobj_t* other)
{
    if (!other)
        return;
    const angle_t fov = FixedToAngle(arg(actor, 1));
    if (fov > 0 && !P_CheckFov(actor, other, fov))
        return;
    if (P_CheckSight(actor, other))
        P_SetMobjState(actor, static_cast<statenum_t>(arg(actor, 0)));
}

void jumpIfCloser(mobj_t* actor, mobj_t* other)
{
    if (other && arg(actor, 1) > P_AproxDistance(actor->x - other->x, actor->y - other->y))
        P_SetMobjState(actor, static_cast<statenum_t>(arg(actor, 0)));
}
} // namespace

void A_JumpIfTargetInSight(mobj_t* actor)
{
    jumpIfInSight(actor, actor->target);
}

void A_JumpIfTargetCloser(mobj_t* actor)
{
    jumpIfCloser(actor, actor->target);
}

void A_JumpIfTracerInSight(mobj_t* actor)
{
    jumpIfInSight(actor, actor->tracer);
}

void A_JumpIfTracerCloser(mobj_t* actor)
{
    jumpIfCloser(actor, actor->tracer);
}

void A_JumpIfFlagsSet(mobj_t* actor)
{
    const auto flags = static_cast<int>(arg(actor, 1));
    const auto flags2 = static_cast<int>(arg(actor, 2));
    if ((actor->flags & flags) == flags && (actor->flags2 & flags2) == flags2)
        P_SetMobjState(actor, static_cast<statenum_t>(arg(actor, 0)));
}

namespace {
// Changes flags, moving the thing in or out of the blockmap and sector
// lists as they say.
void changeFlags(mobj_t* actor, int flags, int flags2, bool add)
{
    const int newFlags = add ? actor->flags | flags : actor->flags & ~flags;
    const bool relink = ((newFlags ^ actor->flags) & (MF_NOBLOCKMAP | MF_NOSECTOR)) != 0;
    if (relink)
        P_UnsetThingPosition(actor);
    actor->flags = newFlags;
    P_ThingsChanged();
    actor->flags2 = add ? actor->flags2 | flags2 : actor->flags2 & ~flags2;
    if (relink)
        P_SetThingPosition(actor);
}
} // namespace

void A_AddFlags(mobj_t* actor)
{
    changeFlags(actor, static_cast<int>(arg(actor, 0)), static_cast<int>(arg(actor, 1)), true);
}

void A_RemoveFlags(mobj_t* actor)
{
    changeFlags(actor, static_cast<int>(arg(actor, 0)), static_cast<int>(arg(actor, 1)), false);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_mbfFeatures, g_mbf21, g_options);

} // namespace engine
