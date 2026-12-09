// SPDX-License-Identifier: GPL-2.0-or-later
//
// The state actions (code pointers) of the original game, as the state
// table (info.cpp) and DEHACKED's [CODEPTR] names (d_deh.cpp) use them.
//
#pragma once

namespace engine {

struct mobj_t;
struct player_t;
struct pspdef_t;

// Action functions, typed: see actionf_t in d_think.h.
void A_Light0(player_t*, pspdef_t*);
void A_WeaponReady(player_t*, pspdef_t*);
void A_Lower(player_t*, pspdef_t*);
void A_Raise(player_t*, pspdef_t*);
void A_Punch(player_t*, pspdef_t*);
void A_ReFire(player_t*, pspdef_t*);
void A_FirePistol(player_t*, pspdef_t*);
void A_Light1(player_t*, pspdef_t*);
void A_FireShotgun(player_t*, pspdef_t*);
void A_Light2(player_t*, pspdef_t*);
void A_FireShotgun2(player_t*, pspdef_t*);
void A_CheckReload(player_t*, pspdef_t*);
void A_OpenShotgun2(player_t*, pspdef_t*);
void A_LoadShotgun2(player_t*, pspdef_t*);
void A_CloseShotgun2(player_t*, pspdef_t*);
void A_FireCGun(player_t*, pspdef_t*);
void A_GunFlash(player_t*, pspdef_t*);
void A_FireMissile(player_t*, pspdef_t*);
void A_Saw(player_t*, pspdef_t*);
void A_FirePlasma(player_t*, pspdef_t*);
void A_BFGsound(player_t*, pspdef_t*);
void A_FireBFG(player_t*, pspdef_t*);
void A_BFGSpray(mobj_t*);
void A_Explode(mobj_t*);
void A_Pain(mobj_t*);
void A_PlayerScream(mobj_t*);
void A_Fall(mobj_t*);
void A_XScream(mobj_t*);
void A_Look(mobj_t*);
void A_Chase(mobj_t*);
void A_FaceTarget(mobj_t*);
void A_PosAttack(mobj_t*);
void A_Scream(mobj_t*);
void A_SPosAttack(mobj_t*);
void A_VileChase(mobj_t*);
void A_VileStart(mobj_t*);
void A_VileTarget(mobj_t*);
void A_VileAttack(mobj_t*);
void A_StartFire(mobj_t*);
void A_Fire(mobj_t*);
void A_FireCrackle(mobj_t*);
void A_Tracer(mobj_t*);
void A_SkelWhoosh(mobj_t*);
void A_SkelFist(mobj_t*);
void A_SkelMissile(mobj_t*);
void A_FatRaise(mobj_t*);
void A_FatAttack1(mobj_t*);
void A_FatAttack2(mobj_t*);
void A_FatAttack3(mobj_t*);
void A_BossDeath(mobj_t*);
void A_CPosAttack(mobj_t*);
void A_CPosRefire(mobj_t*);
void A_TroopAttack(mobj_t*);
void A_SargAttack(mobj_t*);
void A_HeadAttack(mobj_t*);
void A_BruisAttack(mobj_t*);
void A_SkullAttack(mobj_t*);
void A_Metal(mobj_t*);
void A_SpidRefire(mobj_t*);
void A_BabyMetal(mobj_t*);
void A_BspiAttack(mobj_t*);
void A_Hoof(mobj_t*);
void A_CyberAttack(mobj_t*);
void A_PainAttack(mobj_t*);
void A_PainDie(mobj_t*);
void A_KeenDie(mobj_t*);
void A_BrainPain(mobj_t*);
void A_BrainScream(mobj_t*);
void A_BrainDie(mobj_t*);
void A_BrainAwake(mobj_t*);
void A_BrainSpit(mobj_t*);
void A_SpawnSound(mobj_t*);
void A_SpawnFly(mobj_t*);
void A_BrainExplode(mobj_t*);

// MBF's (p_mbf.cpp, p_pspr.cpp)
void A_Mushroom(mobj_t*);
void A_Spawn(mobj_t*);
void A_Turn(mobj_t*);
void A_Face(mobj_t*);
void A_Scratch(mobj_t*);
void A_PlaySound(mobj_t*);
void A_RandomJump(mobj_t*);
void A_LineEffect(mobj_t*);
void A_Die(mobj_t*);
void A_Detonate(mobj_t*);
void A_Stop(mobj_t*);
void A_BetaSkullAttack(mobj_t*);

// MBF21's
void A_SpawnObject(mobj_t*);
void A_MonsterProjectile(mobj_t*);
void A_MonsterBulletAttack(mobj_t*);
void A_MonsterMeleeAttack(mobj_t*);
void A_RadiusDamage(mobj_t*);
void A_NoiseAlert(mobj_t*);
void A_HealChase(mobj_t*);
void A_SeekTracer(mobj_t*);
void A_FindTracer(mobj_t*);
void A_ClearTracer(mobj_t*);
void A_JumpIfHealthBelow(mobj_t*);
void A_JumpIfTargetInSight(mobj_t*);
void A_JumpIfTargetCloser(mobj_t*);
void A_JumpIfTracerInSight(mobj_t*);
void A_JumpIfTracerCloser(mobj_t*);
void A_JumpIfFlagsSet(mobj_t*);
void A_AddFlags(mobj_t*);
void A_RemoveFlags(mobj_t*);
void A_WeaponProjectile(player_t*, pspdef_t*);
void A_WeaponBulletAttack(player_t*, pspdef_t*);
void A_WeaponMeleeAttack(player_t*, pspdef_t*);
void A_WeaponSound(player_t*, pspdef_t*);
void A_WeaponAlert(player_t*, pspdef_t*);
void A_WeaponJump(player_t*, pspdef_t*);
void A_ConsumeAmmo(player_t*, pspdef_t*);
void A_CheckAmmo(player_t*, pspdef_t*);
void A_RefireTo(player_t*, pspdef_t*);
void A_GunFlashTo(player_t*, pspdef_t*);

} // namespace engine
