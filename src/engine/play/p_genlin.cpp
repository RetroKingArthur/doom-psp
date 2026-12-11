// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's generalized line specials: one number (0x2F80 to 0x7FFF) packs
// what a line moves (floor, ceiling, door, locked door, lift, stairs,
// crusher), how it is triggered, and the movement's target, speed,
// direction, delay and changes. As in Boom 2.02 (TeamTNT, 1998) and
// PrBoom+'s complevel 9; for Boom maps (P_Rules().boom).
//
#include "play/p_genlin.h"

#include "core/m_random.h"
#include "core/sounds.h"
#include "core/z_zone.h"
#include "play/p_local.h"
#include "play/p_mbf.h"
#include "render/r_state.h"
#include "sound/s_sound.h"
#include "play/p_rules.h"

#include <cstring>

namespace engine {

namespace {

// The ranges, from the top.
constexpr int GenEnd = 0x8000;
constexpr int GenFloorBase = 0x6000;
constexpr int GenCeilingBase = 0x4000;
constexpr int GenDoorBase = 0x3c00;
constexpr int GenLockedBase = 0x3800;
constexpr int GenLiftBase = 0x3400;
constexpr int GenStairsBase = 0x3000;
constexpr int GenCrusherBase = 0x2F80;

// Every kind: how it is triggered (low three bits).
constexpr int TriggerType = 0x0007;
enum Trigger
{
    WalkOnce,
    WalkMany,
    SwitchOnce,
    SwitchMany,
    GunOnce,
    GunMany,
    PushOnce,
    PushMany,
};

enum Speed
{
    SpeedSlow,
    SpeedNormal,
    SpeedFast,
    SpeedTurbo,
};

// Floors and ceilings.
constexpr int PlaneCrush = 0x1000;
constexpr int PlaneChange = 0x0c00;
constexpr int PlaneTarget = 0x0380;
constexpr int PlaneDirection = 0x0040;
constexpr int PlaneModel = 0x0020; // with no change: monsters allowed
constexpr int PlaneSpeed = 0x0018;

enum FloorTarget
{
    FtoHnF, // highest neighbour floor
    FtoLnF, // lowest neighbour floor
    FtoNnF, // next neighbour floor
    FtoLnC, // lowest neighbour ceiling
    FtoC,   // the ceiling
    FbyST,  // by the shortest lower texture
    Fby24,
    Fby32,
};

enum CeilingTarget
{
    CtoHnC, // highest neighbour ceiling
    CtoLnC, // lowest neighbour ceiling
    CtoNnC, // next neighbour ceiling
    CtoHnF, // highest neighbour floor
    CtoF,   // the floor
    CbyST,  // by the shortest upper texture
    Cby24,
    Cby32,
};

enum Change
{
    NoChange,
    ChangeZero, // texture, and the type cleared
    ChangeTexture,
    ChangeType, // texture and type
};

// Lifts.
constexpr int LiftTarget = 0x0300;
constexpr int LiftDelay = 0x00c0;
constexpr int LiftMonster = 0x0020;
constexpr int LiftSpeed = 0x0018;

enum LiftTargetKind
{
    F2LnF,   // to the lowest neighbour floor
    F2NnF,   // to the next lower neighbour floor
    F2LnC,   // to the lowest neighbour ceiling
    LnF2HnF, // perpetual, between the lowest and highest neighbour floors
};

// Stairs.
constexpr int StairIgnore = 0x0200; // any texture
constexpr int StairDirection = 0x0100;
constexpr int StairStep = 0x00c0;
constexpr int StairMonster = 0x0020;
constexpr int StairSpeed = 0x0018;

// Crushers.
constexpr int CrusherSilent = 0x0040;
constexpr int CrusherMonster = 0x0020;
constexpr int CrusherSpeed = 0x0018;

// Doors.
constexpr int DoorDelay = 0x0300;
constexpr int DoorMonster = 0x0080;
constexpr int DoorKind = 0x0060;
constexpr int DoorSpeed = 0x0018;

enum DoorKindKind
{
    OdCDoor, // open, wait, close
    ODoor,   // open, stay
    CdODoor, // close, wait, open
    CDoor,   // close, stay
};

// Locked doors.
constexpr int LockedKind = 0x0020;
constexpr int LockedSpeed = 0x0018;

int field(int value, int mask)
{
    int shift = 0;
    while (!((mask >> shift) & 1))
        ++shift;
    return (value & mask) >> shift;
}

int trigger(const line_t* line)
{
    return line->special & TriggerType;
}

bool isPushed(int trig)
{
    return trig == PushOnce || trig == PushMany;
}

// The sectors a generalized line acts on: a pushed ("manual") one its
// back sector, the others the tagged ones. Calls `act(sec, secnum)` for
// each not already moving (`busy`); a manual one stops after the first.
// Returns whether any moved.
template <typename Busy, typename Act>
int forEachSector(line_t* line, Busy busy, Act act)
{
    int rtn = 0;
    if (isPushed(trigger(line))) {
        sector_t* sec = line->backsector;
        if (!sec || busy(sec))
            return 0;
        act(sec, static_cast<int>(sec - P_Level().sectors));
        return 1;
    }
    for (int secnum = -1; (secnum = P_FindSectorFromLineTag(line, secnum)) >= 0;) {
        sector_t* sec = &P_Level().sectors[secnum];
        if (busy(sec))
            continue;
        rtn = 1;
        act(sec, secnum);
    }
    return rtn;
}

bool floorBusy(sector_t* sec)
{
    return P_FloorData(sec) != nullptr;
}

bool ceilingBusy(sector_t* sec)
{
    return P_CeilingData(sec) != nullptr;
}

fixed_t clampHeight(fixed_t height)
{
    if (height > 32000)
        height = 32000;
    if (height < -32000)
        height = -32000;
    return height << FRACBITS;
}

floormove_t* newFloor(sector_t* sec)
{
    auto* floor = Z_New<floormove_t>(PU_LEVSPEC);
    std::memset(static_cast<void*>(floor), 0, sizeof(*floor));
    P_AddThinker(&floor->thinker);
    P_FloorData(sec) = floor;
    floor->thinker.start<floormove_t>();
    floor->sector = sec;
    return floor;
}

ceiling_t* newCeiling(sector_t* sec)
{
    auto* ceiling = Z_New<ceiling_t>(PU_LEVSPEC);
    std::memset(static_cast<void*>(ceiling), 0, sizeof(*ceiling));
    P_AddThinker(&ceiling->thinker);
    P_CeilingData(sec) = ceiling;
    ceiling->thinker.start<ceiling_t>();
    ceiling->sector = sec;
    return ceiling;
}

vldoor_t* newDoor(sector_t* sec)
{
    auto* door = Z_New<vldoor_t>(PU_LEVSPEC);
    std::memset(static_cast<void*>(door), 0, sizeof(*door));
    P_AddThinker(&door->thinker);
    P_CeilingData(sec) = door;
    door->thinker.start<vldoor_t>();
    door->sector = sec;
    return door;
}

//
// Floors
//
int EV_DoGenFloor(line_t* line)
{
    const int value = line->special - GenFloorBase;
    const bool crush = field(value, PlaneCrush);
    const int change = field(value, PlaneChange);
    const int target = field(value, PlaneTarget);
    const bool up = field(value, PlaneDirection);
    const bool numericModel = field(value, PlaneModel);
    const int speed = field(value, PlaneSpeed);

    return forEachSector(line, floorBusy, [&](sector_t* sec, int secnum) {
        floormove_t* floor = newFloor(sec);
        floor->crush = crush;
        floor->direction = up ? 1 : -1;
        floor->texture = sec->floorpic;
        floor->newspecial = sec->special;
        floor->type = genFloor;
        floor->speed = FLOORSPEED << speed; // 1, 2, 4, 8

        switch (target) {
        case FtoHnF:
            floor->floordestheight = P_FindHighestFloorSurrounding(sec);
            break;
        case FtoLnF:
            floor->floordestheight = P_FindLowestFloorSurrounding(sec);
            break;
        case FtoNnF:
            floor->floordestheight = up ? P_FindNextHighestFloor(sec, sec->floorheight)
                                        : P_FindNextLowestFloor(sec, sec->floorheight);
            break;
        case FtoLnC:
            floor->floordestheight = P_FindLowestCeilingSurrounding(sec);
            break;
        case FtoC:
            floor->floordestheight = sec->ceilingheight;
            break;
        case FbyST:
            floor->floordestheight =
                clampHeight((sec->floorheight >> FRACBITS) +
                            floor->direction * (P_FindShortestTextureAround(secnum) >> FRACBITS));
            break;
        case Fby24:
            floor->floordestheight = sec->floorheight + floor->direction * 24 * FRACUNIT;
            break;
        case Fby32:
            floor->floordestheight = sec->floorheight + floor->direction * 32 * FRACUNIT;
            break;
        default:
            break;
        }

        if (change == NoChange)
            return;
        // The texture (and type) to take: a neighbour's at the destination
        // (numeric model) or the line's front sector's (trigger model).
        const sector_t* model = line->frontsector;
        if (numericModel) {
            model = target == FtoLnC || target == FtoC
                        ? P_FindModelCeilingSector(floor->floordestheight, secnum)
                        : P_FindModelFloorSector(floor->floordestheight, secnum);
            if (!model)
                return;
        }
        floor->texture = model->floorpic;
        switch (change) {
        case ChangeZero:
            floor->newspecial = 0;
            floor->type = genFloorChg0;
            break;
        case ChangeType:
            floor->newspecial = model->special;
            floor->type = genFloorChgT;
            break;
        case ChangeTexture:
            floor->type = genFloorChg;
            break;
        default:
            break;
        }
    });
}

//
// Ceilings
//
int EV_DoGenCeiling(line_t* line)
{
    const int value = line->special - GenCeilingBase;
    const bool crush = field(value, PlaneCrush);
    const int change = field(value, PlaneChange);
    const int target = field(value, PlaneTarget);
    const bool up = field(value, PlaneDirection);
    const bool numericModel = field(value, PlaneModel);
    const int speed = field(value, PlaneSpeed);

    return forEachSector(line, ceilingBusy, [&](sector_t* sec, int secnum) {
        ceiling_t* ceiling = newCeiling(sec);
        ceiling->crush = crush;
        ceiling->direction = up ? 1 : -1;
        ceiling->texture = sec->ceilingpic;
        ceiling->newspecial = sec->special;
        ceiling->tag = sec->tag;
        ceiling->type = genCeiling;
        ceiling->speed = CEILSPEED << speed;

        fixed_t targheight = sec->ceilingheight;
        switch (target) {
        case CtoHnC:
            targheight = P_FindHighestCeilingSurrounding(sec);
            break;
        case CtoLnC:
            targheight = P_FindLowestCeilingSurrounding(sec);
            break;
        case CtoNnC:
            targheight = up ? P_FindNextHighestCeiling(sec, sec->ceilingheight)
                            : P_FindNextLowestCeiling(sec, sec->ceilingheight);
            break;
        case CtoHnF:
            targheight = P_FindHighestFloorSurrounding(sec);
            break;
        case CtoF:
            targheight = sec->floorheight;
            break;
        case CbyST:
            targheight =
                clampHeight((sec->ceilingheight >> FRACBITS) +
                            ceiling->direction * (P_FindShortestUpperAround(secnum) >> FRACBITS));
            break;
        case Cby24:
            targheight = sec->ceilingheight + ceiling->direction * 24 * FRACUNIT;
            break;
        case Cby32:
            targheight = sec->ceilingheight + ceiling->direction * 32 * FRACUNIT;
            break;
        default:
            break;
        }
        if (up)
            ceiling->topheight = targheight;
        else
            ceiling->bottomheight = targheight;

        if (change != NoChange) {
            const sector_t* model = line->frontsector;
            if (numericModel)
                model = target == CtoHnF || target == CtoF
                            ? P_FindModelFloorSector(targheight, secnum)
                            : P_FindModelCeilingSector(targheight, secnum);
            if (model) {
                ceiling->texture = model->ceilingpic;
                switch (change) {
                case ChangeZero:
                    ceiling->newspecial = 0;
                    ceiling->type = genCeilingChg0;
                    break;
                case ChangeType:
                    ceiling->newspecial = model->special;
                    ceiling->type = genCeilingChgT;
                    break;
                case ChangeTexture:
                    ceiling->type = genCeilingChg;
                    break;
                default:
                    break;
                }
            }
        }
        P_AddActiveCeiling(ceiling);
    });
}

//
// Lifts
//
int EV_DoGenLift(line_t* line)
{
    const int value = line->special - GenLiftBase;
    const int target = field(value, LiftTarget);
    const int delay = field(value, LiftDelay);
    const int speed = field(value, LiftSpeed);

    if (target == LnF2HnF)
        P_ActivateInStasis(line->tag);

    return forEachSector(line, floorBusy, [&](sector_t* sec, int) {
        auto* plat = Z_New<plat_t>(PU_LEVSPEC);
        std::memset(static_cast<void*>(plat), 0, sizeof(*plat));
        P_AddThinker(&plat->thinker);
        plat->sector = sec;
        P_FloorData(sec) = plat;
        plat->thinker.start<plat_t>();
        plat->crush = false;
        plat->tag = line->tag;
        plat->type = genLift;
        plat->high = sec->floorheight;
        plat->status = down;

        switch (target) {
        case F2LnF:
            plat->low = P_FindLowestFloorSurrounding(sec);
            if (plat->low > sec->floorheight)
                plat->low = sec->floorheight;
            break;
        case F2NnF:
            plat->low = P_FindNextLowestFloor(sec, sec->floorheight);
            break;
        case F2LnC:
            plat->low = P_FindLowestCeilingSurrounding(sec);
            if (plat->low > sec->floorheight)
                plat->low = sec->floorheight;
            break;
        case LnF2HnF:
            plat->type = genPerpetual;
            plat->low = P_FindLowestFloorSurrounding(sec);
            if (plat->low > sec->floorheight)
                plat->low = sec->floorheight;
            plat->high = P_FindHighestFloorSurrounding(sec);
            if (plat->high < sec->floorheight)
                plat->high = sec->floorheight;
            plat->status = static_cast<plat_e>(P_Random() & 1);
            break;
        default:
            break;
        }

        plat->speed = PLATSPEED << (speed + 1); // 2, 4, 8, 16

        static constexpr int kDelays[] = {1 * 35, PLATWAIT * 35, 5 * 35, 10 * 35};
        plat->wait = kDelays[delay];

        S_StartSound(&sec->soundorg, sfx_pstart);
        P_AddActivePlat(plat);
    });
}

//
// Stairs
//
int EV_DoGenStairs(line_t* line)
{
    const int value = line->special - GenStairsBase;
    const bool ignoreTexture = field(value, StairIgnore);
    const bool up = field(value, StairDirection);
    const int step = field(value, StairStep);
    const int speedKind = field(value, StairSpeed);

    static constexpr fixed_t kSpeeds[] = {FLOORSPEED / 4, FLOORSPEED / 2, FLOORSPEED * 2,
                                          FLOORSPEED * 4};
    static constexpr fixed_t kSteps[] = {4 * FRACUNIT, 8 * FRACUNIT, 16 * FRACUNIT, 24 * FRACUNIT};
    const fixed_t speed = kSpeeds[speedKind];
    const fixed_t stairsize = kSteps[step];
    const int direction = up ? 1 : -1;

    auto busy = [](sector_t* sec) { return P_FloorData(sec) != nullptr || sec->stairlock != 0; };
    auto newStep = [&](sector_t* sec, fixed_t height) {
        floormove_t* floor = newFloor(sec);
        floor->direction = direction;
        floor->speed = speed;
        floor->floordestheight = height;
        floor->crush = false;
        floor->type = genBuildStair;
    };

    const int rtn = forEachSector(line, busy, [&](sector_t* sec, int secnum) {
        fixed_t height = sec->floorheight + direction * stairsize;
        newStep(sec, height);
        const short texture = sec->floorpic;
        sec->stairlock = -2;
        sec->nextsec = -1;
        sec->prevsec = -1;

        // Each next step: across a two-sided line facing out of this one.
        for (bool ok = true; ok;) {
            ok = false;
            for (int i = 0; i < sec->linecount; i++) {
                line_t* l = sec->lines[i];
                if (!l->backsector || l->frontsector - P_Level().sectors != secnum)
                    continue;
                sector_t* tsec = l->backsector;
                const int newsecnum = static_cast<int>(tsec - P_Level().sectors);
                if (!ignoreTexture && tsec->floorpic != texture)
                    continue;
                if (busy(tsec))
                    continue;
                height += direction * stairsize;
                sec->nextsec = newsecnum;
                tsec->prevsec = secnum;
                tsec->nextsec = -1;
                tsec->stairlock = -2;
                sec = tsec;
                secnum = newsecnum;
                newStep(sec, height);
                ok = true;
                break;
            }
        }
    });
    // The next use builds the other way (a pushed one's does not).
    if (rtn && !isPushed(trigger(line)))
        line->special ^= StairDirection;
    return rtn;
}

//
// Crushers
//
int EV_DoGenCrusher(line_t* line)
{
    const int value = line->special - GenCrusherBase;
    const bool silent = field(value, CrusherSilent);
    const int speed = field(value, CrusherSpeed);

    int rtn = P_ActivateInStasisCeiling(line);
    rtn |= forEachSector(line, ceilingBusy, [&](sector_t* sec, int) {
        ceiling_t* ceiling = newCeiling(sec);
        ceiling->crush = true;
        ceiling->direction = -1;
        ceiling->texture = sec->ceilingpic;
        ceiling->newspecial = sec->special;
        ceiling->tag = sec->tag;
        ceiling->type = silent ? genSilentCrusher : genCrusher;
        ceiling->topheight = sec->ceilingheight;
        ceiling->bottomheight = sec->floorheight + (8 * FRACUNIT);
        ceiling->speed = CEILSPEED << speed;
        ceiling->oldspeed = ceiling->speed;
        P_AddActiveCeiling(ceiling);
    });
    return rtn;
}

//
// Doors
//
int EV_DoGenLockedDoor(line_t* line)
{
    const int value = line->special - GenLockedBase;
    const bool stays = field(value, LockedKind);
    const int speed = field(value, LockedSpeed);

    return forEachSector(line, ceilingBusy, [&](sector_t* sec, int) {
        vldoor_t* door = newDoor(sec);
        door->topwait = VDOORWAIT;
        door->line = line;
        door->topheight = P_FindLowestCeilingSurrounding(sec) - 4 * FRACUNIT;
        door->direction = 1;
        // A manual one lights the tagged sectors as it moves.
        door->lighttag = isPushed(trigger(line)) ? line->tag : 0;
        door->speed = VDOORSPEED << speed;
        if (speed >= SpeedFast)
            door->type = stays ? genBlazeOpen : genBlazeRaise;
        else
            door->type = stays ? genOpen : genRaise;
        S_StartSound(&sec->soundorg, door->speed >= VDOORSPEED * 4 ? sfx_bdopn : sfx_doropn);
    });
}

int EV_DoGenDoor(line_t* line)
{
    const int value = line->special - GenDoorBase;
    const int delay = field(value, DoorDelay);
    const int kind = field(value, DoorKind);
    const int speed = field(value, DoorSpeed);

    return forEachSector(line, ceilingBusy, [&](sector_t* sec, int) {
        vldoor_t* door = newDoor(sec);
        static constexpr int kWaits[] = {35, VDOORWAIT, 2 * VDOORWAIT, 7 * VDOORWAIT};
        door->topwait = kWaits[delay];
        door->speed = VDOORSPEED << speed;
        door->line = line;
        door->lighttag = isPushed(trigger(line)) ? line->tag : 0;
        const bool blaze = speed >= SpeedFast;

        switch (kind) {
        case OdCDoor:
        case ODoor:
            door->direction = 1;
            door->topheight = P_FindLowestCeilingSurrounding(sec) - 4 * FRACUNIT;
            if (door->topheight != sec->ceilingheight)
                S_StartSound(&sec->soundorg, blaze ? sfx_bdopn : sfx_doropn);
            if (kind == OdCDoor)
                door->type = blaze ? genBlazeRaise : genRaise;
            else
                door->type = blaze ? genBlazeOpen : genOpen;
            break;
        case CdODoor:
            door->topheight = sec->ceilingheight;
            door->direction = -1;
            S_StartSound(&sec->soundorg, blaze ? sfx_bdcls : sfx_dorcls);
            door->type = blaze ? genBlazeCdO : genCdO;
            break;
        case CDoor:
            door->topheight = P_FindLowestCeilingSurrounding(sec) - 4 * FRACUNIT;
            door->direction = -1;
            S_StartSound(&sec->soundorg, blaze ? sfx_bdcls : sfx_dorcls);
            door->type = blaze ? genBlazeClose : genClose;
            break;
        default:
            break;
        }
    });
}

using LineFunc = int (*)(line_t*);

// The action of a generalized special and whether `thing` may trigger it
// (null if it is not one or may not), as Boom decides for every trigger.
LineFunc lineAction(line_t* line, mobj_t* thing, bool bossAction)
{
    const int special = static_cast<unsigned short>(line->special);
    const bool monster = !thing->player && !bossAction;

    if (special >= GenEnd || special < GenCrusherBase)
        return nullptr;
    if (special >= GenFloorBase) {
        // Model is "monsters allowed" when nothing changes.
        if (monster && ((special & PlaneChange) || !(special & PlaneModel)))
            return nullptr;
        return EV_DoGenFloor;
    }
    if (special >= GenCeilingBase) {
        if (monster && ((special & PlaneChange) || !(special & PlaneModel)))
            return nullptr;
        return EV_DoGenCeiling;
    }
    if (special >= GenDoorBase) {
        if (monster && (!(special & DoorMonster) || (line->flags & ML_SECRET)))
            return nullptr;
        return EV_DoGenDoor;
    }
    if (special >= GenLockedBase) {
        if (!thing->player || bossAction)
            return nullptr; // only players carry keys
        return EV_DoGenLockedDoor;
    }
    if (special >= GenLiftBase) {
        if (monster && !(special & LiftMonster))
            return nullptr;
        return EV_DoGenLift;
    }
    if (special >= GenStairsBase) {
        if (monster && !(special & StairMonster))
            return nullptr;
        return EV_DoGenStairs;
    }
    if (monster && !(special & CrusherMonster))
        return nullptr;
    return EV_DoGenCrusher;
}

bool isLocked(const line_t* line)
{
    const int special = static_cast<unsigned short>(line->special);
    return special >= GenLockedBase && special < GenDoorBase;
}

} // namespace

bool P_IsGeneralized(int special)
{
    const int s = static_cast<unsigned short>(special);
    return s >= GenCrusherBase && s < GenEnd;
}

bool P_CrossGeneralizedLine(line_t* line, mobj_t* thing, bool bossAction)
{
    if (!P_IsGeneralized(line->special))
        return false;
    const int special = static_cast<unsigned short>(line->special);
    // Boom forgot its walk-over crushers (MBF21 has them).
    if (special < GenStairsBase && !P_Rules().mbf21)
        return true;
    LineFunc func = lineAction(line, thing, bossAction);
    if (!func)
        return true;
    const int trig = trigger(line);
    const bool walk = trig == WalkOnce || trig == WalkMany;
    if (isLocked(line)) {
        if (!walk || !P_CanUnlockGenDoor(line, thing->player))
            return true;
    } else if (!line->tag) {
        return true; // every other walk-over one needs a tag
    }
    if (!walk)
        return true;
    if (func(line) && trig == WalkOnce)
        line->special = 0;
    return true;
}

bool P_UseGeneralizedLine(line_t* line, mobj_t* thing, int side, bool bossAction)
{
    LineFunc func = lineAction(line, thing, bossAction);
    if (!func)
        return false;
    const int trig = trigger(line);
    if (isLocked(line) && !P_CanUnlockGenDoor(line, thing->player))
        return false;
    // A switched one needs a tag (a pushed one acts on its back sector).
    if (!line->tag && !isPushed(trig))
        return false;
    switch (trig) {
    case PushOnce:
        if (!side && func(line))
            line->special = 0;
        return true;
    case PushMany:
        if (!side)
            func(line);
        return true;
    case SwitchOnce:
        if (func(line))
            P_ChangeSwitchTexture(line, 0);
        return true;
    case SwitchMany:
        if (func(line))
            P_ChangeSwitchTexture(line, 1);
        return true;
    default:
        return false; // not used (a boss action tries it as walk-over)
    }
}

void P_ShootGeneralizedLine(line_t* line, mobj_t* thing)
{
    LineFunc func = lineAction(line, thing, false);
    if (!func)
        return;
    if (isLocked(line) && !P_CanUnlockGenDoor(line, thing->player))
        return;
    if (!line->tag)
        return;
    const int trig = trigger(line);
    if ((trig == GunOnce || trig == GunMany) && func(line))
        P_ChangeSwitchTexture(line, trig == GunMany);
}

} // namespace engine
