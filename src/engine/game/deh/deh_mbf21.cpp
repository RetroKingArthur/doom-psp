// SPDX-License-Identifier: GPL-2.0-or-later
//
// MBF21's fields, flags and actions.
//
#include "game/deh/deh_fields.h"

#include "core/info_actions.h"
#include "game/deh/deh_dsdhacked.h"
#include "play/p_mobj.h"

namespace engine::deh {

namespace {

const NamedFlag kThingFlags2[] = {
    {"LOGRAV", MF2_LOGRAV},
    {"SHORTMRANGE", MF2_SHORTMRANGE},
    {"DMGIGNORED", MF2_DMGIGNORED},
    {"NORADIUSDMG", MF2_NORADIUSDMG},
    {"FORCERADIUSDMG", MF2_FORCERADIUSDMG},
    {"HIGHERMPROB", MF2_HIGHERMPROB},
    {"RANGEHALF", MF2_RANGEHALF},
    {"NOTHRESHOLD", MF2_NOTHRESHOLD},
    {"LONGMELEE", MF2_LONGMELEE},
    {"BOSS", MF2_BOSS},
    {"MAP07BOSS1", MF2_MAP07BOSS1},
    {"MAP07BOSS2", MF2_MAP07BOSS2},
    {"E1M8BOSS", MF2_E1M8BOSS},
    {"E2M8BOSS", MF2_E2M8BOSS},
    {"E3M8BOSS", MF2_E3M8BOSS},
    {"E4M6BOSS", MF2_E4M6BOSS},
    {"E4M8BOSS", MF2_E4M8BOSS},
    {"RIP", MF2_RIP},
    {"FULLVOLSOUNDS", MF2_FULLVOLSOUNDS},
};

const NamedFlag kWeaponFlags[] = {
    {"NOTHRUST", WPF_NOTHRUST},
    {"SILENT", WPF_SILENT},
    {"NOAUTOFIRE", WPF_NOAUTOFIRE},
    {"FLEEMELEE", WPF_FLEEMELEE},
    {"AUTOSWITCHFROM", WPF_AUTOSWITCHFROM},
    {"NOAUTOSWITCHTO", WPF_NOAUTOSWITCHTO},
};

const NamedFlag kFrameFlags[] = {
    {"SKILL5FAST", STATEF_SKILL5FAST},
};

const Field<mobjinfo_t> kThings[] = {
    {"mbf21 bits", Takes::Flags,
     [](mobjinfo_t& thing, long bits) { thing.flags2 = static_cast<int>(bits); }, kThingFlags2},
    DEH_FIELD(mobjinfo_t, "infighting group", Number, infighting_group),
    DEH_FIELD(mobjinfo_t, "projectile group", Number, projectile_group),
    DEH_FIELD(mobjinfo_t, "splash group", Number, splash_group),
    DEH_FIELD(mobjinfo_t, "rip sound", Number, ripsound),
    DEH_FIELD(mobjinfo_t, "fast speed", Number, altspeed),
    DEH_FIELD(mobjinfo_t, "melee range", Number, meleerange),
};

// Args1 to Args8, an action's arguments.
template <int N>
void setArgument(FrameEdit& frame, long value)
{
    frame.state.args[N - 1] = value;
    noteArgument(frame.place, N - 1, value);
}

const Field<FrameEdit> kFrames[] = {
    {"mbf21 bits", Takes::Flags,
     [](FrameEdit& frame, long bits) { frame.state.flags = static_cast<int>(bits); }, kFrameFlags},
    {"args1", Takes::Number, &setArgument<1>},
    {"args2", Takes::Number, &setArgument<2>},
    {"args3", Takes::Number, &setArgument<3>},
    {"args4", Takes::Number, &setArgument<4>},
    {"args5", Takes::Number, &setArgument<5>},
    {"args6", Takes::Number, &setArgument<6>},
    {"args7", Takes::Number, &setArgument<7>},
    {"args8", Takes::Number, &setArgument<8>},
};

const Field<weaponinfo_t> kWeapons[] = {
    {"mbf21 bits", Takes::Flags,
     [](weaponinfo_t& weapon, long bits) { weapon.flags = static_cast<int>(bits); }, kWeaponFlags},
    {"ammo per shot", Takes::Number,
     [](weaponinfo_t& weapon, long value) {
         weapon.ammopershot = static_cast<int>(value);
         weapon.ammopershotSet = true;
     }},
};

#define A(name) {#name, actionf_t(A_##name)}
// (Its first argument: a frame to go to; a thing to spawn.)
#define JUMP(name)  {#name, actionf_t(A_##name), Means::Frame}
#define SPAWN(name) {#name, actionf_t(A_##name), Means::Thing}
const NamedAction kActions[] = {
    SPAWN(SpawnObject),
    SPAWN(MonsterProjectile),
    {"MonsterBulletAttack",
     actionf_t(A_MonsterBulletAttack),
     Means::Number,
     Means::Number,
     true,
     {0, 0, 1, 3, 5}},
    {"MonsterMeleeAttack",
     actionf_t(A_MonsterMeleeAttack),
     Means::Number,
     Means::Number,
     true,
     {3, 8, 0, 0}},
    A(RadiusDamage),
    A(NoiseAlert),
    JUMP(HealChase),
    A(SeekTracer),
    {"FindTracer", actionf_t(A_FindTracer), Means::Number, Means::Number, true, {0, 10}},
    A(ClearTracer),
    JUMP(JumpIfHealthBelow),
    JUMP(JumpIfTargetInSight),
    JUMP(JumpIfTargetCloser),
    JUMP(JumpIfTracerInSight),
    JUMP(JumpIfTracerCloser),
    JUMP(JumpIfFlagsSet),
    A(AddFlags),
    A(RemoveFlags),
    SPAWN(WeaponProjectile),
    {"WeaponBulletAttack",
     actionf_t(A_WeaponBulletAttack),
     Means::Number,
     Means::Number,
     true,
     {0, 0, 1, 5, 3}},
    {"WeaponMeleeAttack",
     actionf_t(A_WeaponMeleeAttack),
     Means::Number,
     Means::Number,
     true,
     {2, 10, 1 * FRACUNIT, 0, 0}},
    A(WeaponSound),
    A(WeaponAlert),
    JUMP(WeaponJump),
    A(ConsumeAmmo),
    JUMP(CheckAmmo),
    JUMP(RefireTo),
    JUMP(GunFlashTo),
};
#undef SPAWN
#undef JUMP
#undef A

} // namespace

const Standard kMbf21 = {"MBF21", kThings, kFrames, kWeapons, {}, kActions};

} // namespace engine::deh
