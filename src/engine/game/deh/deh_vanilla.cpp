// SPDX-License-Identifier: GPL-2.0-or-later
//
// DeHackEd's own fields: the patch format of DeHackEd 3.0 (patch format 6).
//
#include "game/deh/deh_fields.h"

#include "core/deh_tables.h"
#include "core/info_actions.h"
#include "core/sounds.h"
#include "game/deh/deh_dsdhacked.h"
#include "play/p_mobj.h"

#include <array>

namespace engine::deh {

namespace {

const NamedFlag kBits[] = {
    {"SPECIAL", MF_SPECIAL},
    {"SOLID", MF_SOLID},
    {"SHOOTABLE", MF_SHOOTABLE},
    {"NOSECTOR", MF_NOSECTOR},
    {"NOBLOCKMAP", MF_NOBLOCKMAP},
    {"AMBUSH", MF_AMBUSH},
    {"JUSTHIT", MF_JUSTHIT},
    {"JUSTATTACKED", MF_JUSTATTACKED},
    {"SPAWNCEILING", MF_SPAWNCEILING},
    {"NOGRAVITY", MF_NOGRAVITY},
    {"DROPOFF", MF_DROPOFF},
    {"PICKUP", MF_PICKUP},
    {"NOCLIP", MF_NOCLIP},
    {"SLIDE", MF_SLIDE},
    {"FLOAT", MF_FLOAT},
    {"TELEPORT", MF_TELEPORT},
    {"MISSILE", MF_MISSILE},
    {"DROPPED", MF_DROPPED},
    {"SHADOW", MF_SHADOW},
    {"NOBLOOD", MF_NOBLOOD},
    {"CORPSE", MF_CORPSE},
    {"INFLOAT", MF_INFLOAT},
    {"COUNTKILL", MF_COUNTKILL},
    {"COUNTITEM", MF_COUNTITEM},
    {"SKULLFLY", MF_SKULLFLY},
    {"NOTDMATCH", MF_NOTDMATCH},
    {"TRANSLATION", MF_TRANSLATION},
    {"TRANSLATION1", 1u << MF_TRANSSHIFT},
    {"TRANSLATION2", 2u << MF_TRANSSHIFT},
    {"UNUSED1", 1u << 28},
    {"UNUSED2", 1u << 29},
    {"UNUSED3", 1u << 30},
    {"UNUSED4", 1u << 31},
};

const Field<mobjinfo_t> kThings[] = {
    {"bits", Takes::Flags,
     [](mobjinfo_t& thing, long bits) {
         thing.flags = static_cast<int>(bits);
         if (thing.flags & (MF_TOUCHY | MF_BOUNCES | MF_FRIEND))
             noteMbfFlags();
     },
     kBits, kBoomThingBits},
    DEH_FIELD(mobjinfo_t, "id #", Number, doomednum),
    DEH_FIELD(mobjinfo_t, "initial frame", Frame, spawnstate),
    DEH_FIELD(mobjinfo_t, "hit points", Number, spawnhealth),
    DEH_FIELD(mobjinfo_t, "first moving frame", Frame, seestate),
    DEH_FIELD(mobjinfo_t, "alert sound", Number, seesound),
    DEH_FIELD(mobjinfo_t, "reaction time", Number, reactiontime),
    DEH_FIELD(mobjinfo_t, "attack sound", Number, attacksound),
    DEH_FIELD(mobjinfo_t, "injury frame", Frame, painstate),
    DEH_FIELD(mobjinfo_t, "pain chance", Number, painchance),
    DEH_FIELD(mobjinfo_t, "pain sound", Number, painsound),
    DEH_FIELD(mobjinfo_t, "close attack frame", Frame, meleestate),
    DEH_FIELD(mobjinfo_t, "far attack frame", Frame, missilestate),
    DEH_FIELD(mobjinfo_t, "death frame", Frame, deathstate),
    DEH_FIELD(mobjinfo_t, "exploding frame", Frame, xdeathstate),
    DEH_FIELD(mobjinfo_t, "death sound", Number, deathsound),
    DEH_FIELD(mobjinfo_t, "speed", Number, speed),
    DEH_FIELD(mobjinfo_t, "width", Number, radius),
    DEH_FIELD(mobjinfo_t, "height", Number, height),
    DEH_FIELD(mobjinfo_t, "mass", Number, mass),
    DEH_FIELD(mobjinfo_t, "missile damage", Number, damage),
    DEH_FIELD(mobjinfo_t, "action sound", Number, activesound),
    DEH_FIELD(mobjinfo_t, "respawn frame", Frame, raisestate),
};

const Field<FrameEdit> kFrames[] = {
    DEH_FIELD(FrameEdit, "sprite number", Sprite, state.sprite),
    DEH_FIELD(FrameEdit, "sprite subnumber", Number, state.frame),
    DEH_FIELD(FrameEdit, "duration", Number, state.tics),
    DEH_FIELD(FrameEdit, "next frame", Frame, state.nextstate),
    DEH_FIELD(FrameEdit, "unknown 2", Number, state.misc2),
    {"unknown 1", Takes::Number,
     [](FrameEdit& frame, long value) {
         frame.state.misc1 = value;
         noteUnknown1(frame.place, value); // (a frame or a thing, for some actions)
     }},
    {"codep frame", Takes::Number,
     [](FrameEdit& frame, long value) { frame.state.action = originalAction(value); }},
    {"action pointer", Takes::Number,
     [](FrameEdit& frame, long value) { frame.state.action = originalAction(value); }},
};

const Field<weaponinfo_t> kWeapons[] = {
    DEH_FIELD(weaponinfo_t, "ammo type", Number, ammo),
    // DeHackEd's names for these two are swapped (Chocolate Doom).
    DEH_FIELD(weaponinfo_t, "deselect frame", Frame, upstate),
    DEH_FIELD(weaponinfo_t, "select frame", Frame, downstate),
    DEH_FIELD(weaponinfo_t, "bobbing frame", Frame, readystate),
    DEH_FIELD(weaponinfo_t, "shooting frame", Frame, atkstate),
    DEH_FIELD(weaponinfo_t, "firing frame", Frame, flashstate),
};

const Field<DehMisc> kMisc[] = {
    DEH_FIELD(DehMisc, "initial health", Number, initialHealth),
    DEH_FIELD(DehMisc, "initial bullets", Number, initialBullets),
    DEH_FIELD(DehMisc, "max health", Number, maxHealth),
    DEH_FIELD(DehMisc, "max armor", Number, maxArmor),
    DEH_FIELD(DehMisc, "green armor class", Number, greenArmorClass),
    DEH_FIELD(DehMisc, "blue armor class", Number, blueArmorClass),
    DEH_FIELD(DehMisc, "max soulsphere", Number, maxSoulsphere),
    DEH_FIELD(DehMisc, "soulsphere health", Number, soulsphereHealth),
    DEH_FIELD(DehMisc, "megasphere health", Number, megasphereHealth),
    DEH_FIELD(DehMisc, "god mode health", Number, godModeHealth),
    DEH_FIELD(DehMisc, "idfa armor", Number, idfaArmor),
    DEH_FIELD(DehMisc, "idfa armor class", Number, idfaArmorClass),
    DEH_FIELD(DehMisc, "idkfa armor", Number, idkfaArmor),
    DEH_FIELD(DehMisc, "idkfa armor class", Number, idkfaArmorClass),
    {"bfg cells/shot", Takes::Number,
     [](DehMisc& misc, long value) {
         misc.bfgCellsPerShot = static_cast<int>(value);
         // (MBF21: also the BFG's ammo per shot.)
         weaponinfo_t& bfg = DEH_EditWeaponInfo()[wp_bfg];
         bfg.ammopershot = static_cast<int>(value);
         bfg.ammopershotSet = true;
     }},
    {"monsters infight", Takes::Number,
     // DeHackEd: 202 off, 221 on
     [](DehMisc& misc, long value) { misc.speciesInfighting = value == 221; }},
};

#define A(name) {#name, actionf_t(A_##name)}
const NamedAction kActions[] = {
    {"NULL", actionf_t()},
    A(Light0),
    A(WeaponReady),
    A(Lower),
    A(Raise),
    A(Punch),
    A(ReFire),
    A(FirePistol),
    A(Light1),
    A(FireShotgun),
    A(Light2),
    A(FireShotgun2),
    A(CheckReload),
    A(OpenShotgun2),
    A(LoadShotgun2),
    A(CloseShotgun2),
    A(FireCGun),
    A(GunFlash),
    A(FireMissile),
    A(Saw),
    A(FirePlasma),
    A(BFGsound),
    A(FireBFG),
    A(BFGSpray),
    A(Explode),
    A(Pain),
    A(PlayerScream),
    A(Fall),
    A(XScream),
    A(Look),
    A(Chase),
    A(FaceTarget),
    A(PosAttack),
    A(Scream),
    A(SPosAttack),
    A(VileChase),
    A(VileStart),
    A(VileTarget),
    A(VileAttack),
    A(StartFire),
    A(Fire),
    A(FireCrackle),
    A(Tracer),
    A(SkelWhoosh),
    A(SkelFist),
    A(SkelMissile),
    A(FatRaise),
    A(FatAttack1),
    A(FatAttack2),
    A(FatAttack3),
    A(BossDeath),
    A(CPosAttack),
    A(CPosRefire),
    A(TroopAttack),
    A(SargAttack),
    A(HeadAttack),
    A(BruisAttack),
    A(SkullAttack),
    A(Metal),
    A(SpidRefire),
    A(BabyMetal),
    A(BspiAttack),
    A(Hoof),
    A(CyberAttack),
    A(PainAttack),
    A(PainDie),
    A(KeenDie),
    A(BrainPain),
    A(BrainScream),
    A(BrainDie),
    A(BrainAwake),
    A(BrainSpit),
    A(SpawnSound),
    A(SpawnFly),
    A(BrainExplode),
};
#undef A

std::array<actionf_t, NUMSTATES>& originalActions()
{
    static std::array<actionf_t, NUMSTATES> actions = [] {
        std::array<actionf_t, NUMSTATES> a{};
        for (int i = 0; i < NUMSTATES; ++i)
            a[static_cast<std::size_t>(i)] = DEH_EditStates()[i].action;
        return a;
    }();
    return actions;
}

} // namespace

actionf_t originalAction(long n)
{
    return n >= 0 && n < NUMSTATES ? originalActions()[static_cast<std::size_t>(n)] : actionf_t();
}

const Standard kVanilla = {"DeHackEd", kThings, kFrames, kWeapons, kMisc, kActions};

} // namespace engine::deh
