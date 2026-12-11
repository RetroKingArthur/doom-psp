// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
// $Log:$
//
// DESCRIPTION:
//	Implements special effects:
//	Texture animation, height or lighting changes
//	 according to adjacent sectors, respective
//	 utility functions, etc.
//	Line Tag handling. Line and Sector triggers.
//
//-----------------------------------------------------------------------------

#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/doomdef.h"
#include "core/per_game.h"
#include "core/doomstat.h"

#include "sys/i_system.h"
#include "core/z_zone.h"
#include "core/m_argv.h"
#include "core/m_random.h"
#include "wad/w_wad.h"

#include "render/r_local.h"
#include "play/p_boom.h"
#include "play/p_genlin.h"
#include "play/p_mbf.h"
#include "play/p_scroll.h"
#include "play/p_local.h"
#include "render/r_sky.h"

#include "game/g_game.h"

#include "sound/s_sound.h"

// State.
#include "render/r_state.h"

// Data.
#include "core/sounds.h"
#include "game/d_options.h"
#include "game/g_session.h"
#include "play/p_rules.h"

namespace engine {


//
// Animating textures and planes
// There is another anim_t used in wi_stuff, unrelated.
//
struct anim_t
{
    boolean istexture;
    int picnum;
    int basepic;
    int numpics;
    int speed;
};

//
//      source animation definition
//
struct animdef_t
{
    int istexture; // 0: flat, 1: texture, -1: end of table
    char endname[9];
    char startname[9];
    int speed;
};


//
// P_InitPicAnims
//

// Floor/ceiling animation sequences,
//  defined by first and last frame,
//  i.e. the flat (64x64 tile) name to
//  be used.
// The full animation sequence is given
//  using all the flats between the start
//  and end entry, in the order found in
//  the WAD file.
//
static animdef_t animdefs[] = {{false, "NUKAGE3", "NUKAGE1", 8},
                               {false, "FWATER4", "FWATER1", 8},
                               {false, "SWATER4", "SWATER1", 8},
                               {false, "LAVA4", "LAVA1", 8},
                               {false, "BLOOD3", "BLOOD1", 8},

                               // DOOM II flat animations.
                               {false, "RROCK08", "RROCK05", 8},
                               {false, "SLIME04", "SLIME01", 8},
                               {false, "SLIME08", "SLIME05", 8},
                               {false, "SLIME12", "SLIME09", 8},

                               {true, "BLODGR4", "BLODGR1", 8},
                               {true, "SLADRIP3", "SLADRIP1", 8},

                               {true, "BLODRIP4", "BLODRIP1", 8},
                               {true, "FIREWALL", "FIREWALA", 8},
                               {true, "GSTFONT3", "GSTFONT1", 8},
                               {true, "FIRELAVA", "FIRELAV3", 8},
                               {true, "FIREMAG3", "FIREMAG1", 8},
                               {true, "FIREBLU2", "FIREBLU1", 8},
                               {true, "ROCKRED3", "ROCKRED1", 8},

                               {true, "BFALL4", "BFALL1", 8},
                               {true, "SFALL4", "SFALL1", 8},
                               {true, "WFALL4", "WFALL1", 8},
                               {true, "DBRAIN4", "DBRAIN1", 8},

                               {-1}};

static std::vector<anim_t> g_anims; // see P_InitPicAnims
static anim_t* anims = nullptr;
static anim_t* lastanim = nullptr;

namespace {
void markAnimated(std::vector<char>& present, bool textures)
{
    for (const anim_t* a = anims; a < lastanim; ++a) {
        if (a->istexture != textures)
            continue;
        bool any = false;
        for (int i = 0; i < a->numpics; ++i)
            any = any || present[a->basepic + i];
        if (any)
            for (int i = 0; i < a->numpics; ++i)
                present[a->basepic + i] = 1;
    }
}
} // namespace

void P_MarkAnimatedFlats(std::vector<char>& present)
{
    markAnimated(present, false);
}

void P_MarkAnimatedTextures(std::vector<char>& present)
{
    markAnimated(present, true);
    P_MarkSwitchTextures(present);
}


//
//      Animating line specials
//
constexpr auto MAXLINEANIMS = 64;

// Scrolling line specials (filled by P_SpawnSpecials).
static short numlinespecials;
// (The original games had room for MAXLINEANIMS and overran it.)
static std::vector<line_t*> linespeciallist(MAXLINEANIMS);


// One animation, as an animdefs entry or an ANIMATED record has it. Skips
// one whose textures or flats the WADs do not have (another episode's).
static void addAnimation(bool texture, const char* start, const char* end, int speed, bool strict)
{
    anim_t a{};
    if (texture) {
        if (R_CheckTextureNumForName(start) == -1 || R_CheckTextureNumForName(end) == -1)
            return;
        a.picnum = R_TextureNumForName(end);
        a.basepic = R_TextureNumForName(start);
    } else {
        if (R_CheckFlatNumForName(start) == -1 || R_CheckFlatNumForName(end) == -1)
            return;
        a.picnum = R_FlatNumForName(end);
        a.basepic = R_FlatNumForName(start);
    }
    a.istexture = texture;
    a.numpics = a.picnum - a.basepic + 1;
    if (a.numpics < 2) {
        if (strict)
            I_Error("P_InitPicAnims: bad cycle from %s to %s", start, end);
        return;
    }
    a.speed = speed;
    g_anims.push_back(a);
}

// Animated flats and textures: Boom's ANIMATED lump when the WADs have one
// (it replaces the original table), else the original table. ANIMATED is
// 23-byte records: type (0 flat, 1 texture; bit 0), last and first names
// (9 bytes each), speed (32 bits); type 255 ends it.
void P_InitPicAnims()
{
    g_anims.clear();
    const int lump = W_CheckNumForName("ANIMATED");
    if (lump >= 0) {
        auto* data = W_CacheLumpNumAs<unsigned char>(lump, PU_STATIC);
        const int length = W_LumpLength(lump);
        for (int at = 0; at + 23 <= length && data[at] != 0xff; at += 23) {
            char last[9] = {};
            char first[9] = {};
            std::memcpy(last, data + at + 1, 8);
            std::memcpy(first, data + at + 10, 8);
            const int speed = data[at + 19] | data[at + 20] << 8 | data[at + 21] << 16 |
                              static_cast<int>(static_cast<unsigned>(data[at + 22]) << 24);
            addAnimation(data[at] & 1, first, last, speed, false);
        }
        Z_ChangeTag(data, PU_CACHE);
    } else {
        for (int i = 0; animdefs[i].istexture != -1; i++)
            addAnimation(animdefs[i].istexture, animdefs[i].startname, animdefs[i].endname,
                         animdefs[i].speed, true);
    }
    anims = g_anims.data();
    lastanim = anims + g_anims.size();
}


//
// UTILITIES
//


//
// getSide()
// Will return a side_t*
//  given the number of the current sector,
//  the line number, and the side (0/1) that you want.
//
side_t* getSide(int currentSector, int line, int side)
{
    return &P_Level().sides[(P_Level().sectors[currentSector].lines[line])->sidenum[side]];
}


//
// getSector()
// Will return a sector_t*
//  given the number of the current sector,
//  the line number and the side (0/1) that you want.
//
sector_t* getSector(int currentSector, int line, int side)
{
    return P_Level().sides[(P_Level().sectors[currentSector].lines[line])->sidenum[side]].sector;
}


//
// twoSided()
// Given the sector number and the line number,
//  it will tell you whether the line is two-sided or not.
//
int twoSided(int sector, int line)
{
    const line_t* l = P_Level().sectors[sector].lines[line];
    // Boom: a line with a back side, whatever its flag says.
    if (P_Rules().boom)
        return l->sidenum[1] != -1;
    return l->flags & ML_TWOSIDED;
}


//
// getNextSector()
// Return sector_t * of sector next to current.
// nullptr if not two-sided line
//
sector_t* getNextSector(line_t* line, sector_t* sec)
{
    if (P_Rules().boom) {
        // Boom: any line with a back side; one with this sector on both
        // sides has no other.
        if (line->frontsector == sec)
            return line->backsector != sec ? line->backsector : nullptr;
        return line->frontsector;
    }

    if (!(line->flags & ML_TWOSIDED))
        return nullptr;

    if (line->frontsector == sec)
        return line->backsector;

    return line->frontsector;
}


namespace {
// Boom's: the floor (or ceiling) height around the sector nearest to
// `current` above it (or below it), or `current` if there is none.
fixed_t nearestAround(sector_t* sec, fixed_t current, fixed_t sector_t::* plane, bool above)
{
    bool found = false;
    fixed_t best = current;
    for (int i = 0; i < sec->linecount; i++) {
        const sector_t* other = getNextSector(sec->lines[i], sec);
        if (!other)
            continue;
        const fixed_t h = other->*plane;
        if (above ? h <= current : h >= current)
            continue;
        if (!found || (above ? h < best : h > best)) {
            best = h;
            found = true;
        }
    }
    return best;
}
} // namespace


//
// P_FindLowestFloorSurrounding()
// FIND LOWEST FLOOR HEIGHT IN SURROUNDING SECTORS
//
fixed_t P_FindLowestFloorSurrounding(sector_t* sec)
{
    int i;
    line_t* check;
    sector_t* other;
    fixed_t floor = sec->floorheight;

    for (i = 0; i < sec->linecount; i++) {
        check = sec->lines[i];
        other = getNextSector(check, sec);

        if (!other)
            continue;

        if (other->floorheight < floor)
            floor = other->floorheight;
    }
    return floor;
}


//
// P_FindHighestFloorSurrounding()
// FIND HIGHEST FLOOR HEIGHT IN SURROUNDING SECTORS
//
fixed_t P_FindHighestFloorSurrounding(sector_t* sec)
{
    int i;
    line_t* check;
    sector_t* other;
    fixed_t floor = P_Rules().boom ? -32000 * FRACUNIT : -500 * FRACUNIT;

    for (i = 0; i < sec->linecount; i++) {
        check = sec->lines[i];
        other = getNextSector(check, sec);

        if (!other)
            continue;

        if (other->floorheight > floor)
            floor = other->floorheight;
    }
    return floor;
}


//
// P_FindNextHighestFloor
// FIND NEXT HIGHEST FLOOR IN SURROUNDING SECTORS
// Note: this should be doable w/o a fixed array.

// 20 adjoining sectors max!
constexpr auto MAX_ADJOINING_SECTORS = 20;

fixed_t P_FindNextHighestFloor(sector_t* sec, int currentheight)
{
    int i;
    int h;
    int min;
    line_t* check;
    sector_t* other;
    fixed_t height = currentheight;

    if (P_Rules().boom) // Boom: any number of neighbours
        return nearestAround(sec, currentheight, &sector_t::floorheight, true);

    fixed_t heightlist[MAX_ADJOINING_SECTORS];

    for (i = 0, h = 0; i < sec->linecount; i++) {
        check = sec->lines[i];
        other = getNextSector(check, sec);

        if (!other)
            continue;

        if (other->floorheight > height)
            heightlist[h++] = other->floorheight;

        // Check for overflow. Exit.
        if (h >= MAX_ADJOINING_SECTORS) {
            I_Printf("Sector with more than 20 adjoining sectors\n");
            break;
        }
    }

    // Find lowest height in list
    if (!h)
        return currentheight;

    min = heightlist[0];

    // Range checking?
    for (i = 1; i < h; i++)
        if (heightlist[i] < min)
            min = heightlist[i];

    return min;
}


//
// FIND LOWEST CEILING IN THE SURROUNDING SECTORS
//
fixed_t P_FindLowestCeilingSurrounding(sector_t* sec)
{
    int i;
    line_t* check;
    sector_t* other;
    fixed_t height = P_Rules().boom ? 32000 * FRACUNIT : MAXINT;

    for (i = 0; i < sec->linecount; i++) {
        check = sec->lines[i];
        other = getNextSector(check, sec);

        if (!other)
            continue;

        if (other->ceilingheight < height)
            height = other->ceilingheight;
    }
    return height;
}


//
// FIND HIGHEST CEILING IN THE SURROUNDING SECTORS
//
fixed_t P_FindHighestCeilingSurrounding(sector_t* sec)
{
    int i;
    line_t* check;
    sector_t* other;
    fixed_t height = P_Rules().boom ? -32000 * FRACUNIT : 0;

    for (i = 0; i < sec->linecount; i++) {
        check = sec->lines[i];
        other = getNextSector(check, sec);

        if (!other)
            continue;

        if (other->ceilingheight > height)
            height = other->ceilingheight;
    }
    return height;
}


//
// Boom's searches (see p_spec.h)
//
fixed_t P_FindNextLowestFloor(sector_t* sec, int currentheight)
{
    return nearestAround(sec, currentheight, &sector_t::floorheight, false);
}

fixed_t P_FindNextLowestCeiling(sector_t* sec, int currentheight)
{
    return nearestAround(sec, currentheight, &sector_t::ceilingheight, false);
}

fixed_t P_FindNextHighestCeiling(sector_t* sec, int currentheight)
{
    return nearestAround(sec, currentheight, &sector_t::ceilingheight, true);
}

namespace {
// The shortest lower (or upper) texture on the sector's two-sided lines.
fixed_t shortestTextureAround(int secnum, short side_t::* texture)
{
    fixed_t minsize = 32000 << FRACBITS;
    const sector_t* sec = &P_Level().sectors[secnum];
    for (int i = 0; i < sec->linecount; i++) {
        if (!twoSided(secnum, i))
            continue;
        for (int s = 0; s < 2; ++s) {
            const short tex = getSide(secnum, i, s)->*texture;
            if (tex > 0 && R_Data().textureheight[tex] < minsize)
                minsize = R_Data().textureheight[tex];
        }
    }
    return minsize;
}

// The sector across the sector's first two-sided line with a floor (or
// ceiling) at `height`.
sector_t* modelSector(fixed_t height, int secnum, fixed_t sector_t::* plane)
{
    const int linecount = P_Level().sectors[secnum].linecount;
    for (int i = 0; i < linecount; i++) {
        if (!twoSided(secnum, i))
            continue;
        sector_t* other = getSide(secnum, i, 0)->sector - P_Level().sectors == secnum
                              ? getSector(secnum, i, 1)
                              : getSector(secnum, i, 0);
        if (other->*plane == height)
            return other;
    }
    return nullptr;
}
} // namespace

fixed_t P_FindShortestTextureAround(int secnum)
{
    return shortestTextureAround(secnum, &side_t::bottomtexture);
}

fixed_t P_FindShortestUpperAround(int secnum)
{
    return shortestTextureAround(secnum, &side_t::toptexture);
}

sector_t* P_FindModelFloorSector(fixed_t floordestheight, int secnum)
{
    return modelSector(floordestheight, secnum, &sector_t::floorheight);
}

sector_t* P_FindModelCeilingSector(fixed_t ceildestheight, int secnum)
{
    return modelSector(ceildestheight, secnum, &sector_t::ceilingheight);
}

int P_FindLineFromLineTag(const line_t* line, int start)
{
    for (int i = start + 1; i < P_Level().lines.size(); i++)
        if (P_Level().lines[i].tag == line->tag)
            return i;
    return -1;
}


//
// RETURN NEXT SECTOR # THAT LINE TAG REFERS TO
//
int P_FindSectorFromLineTag(line_t* line, int start)
{
    int i;

    for (i = start + 1; i < P_Level().sectors.size(); i++)
        if (P_Level().sectors[i].tag == line->tag)
            return i;

    return -1;
}


//
// Find minimum light from an adjacent sector
//
int P_FindMinSurroundingLight(sector_t* sector, int max)
{
    int i;
    int min;
    line_t* line;
    sector_t* check;

    min = max;
    for (i = 0; i < sector->linecount; i++) {
        line = sector->lines[i];
        check = getNextSector(line, sector);

        if (!check)
            continue;

        if (check->lightlevel < min)
            min = check->lightlevel;
    }
    return min;
}


//
// EVENTS
// Events are operations triggered by using, crossing,
// or shooting special lines, or by timed thinkers.
//

//
// P_CrossSpecialLine - TRIGGER
// Called every time a thing origin is about
//  to cross a line with a non 0 special.
//
namespace spec_internal {
bool bossAction = false;
} // namespace spec_internal

static void crossSpecialLine(line_t* line, int side, mobj_t* thing);

void P_CrossSpecialLine(int linenum, int side, mobj_t* thing)
{
    crossSpecialLine(&P_Level().lines[linenum], side, thing);
}

void P_CrossSpecialLinePtr(line_t* line, int side, mobj_t* thing)
{
    crossSpecialLine(line, side, thing);
}

void P_BossLineAction(mobj_t* boss, int special, int tag)
{
    if (P_Level().lines.size() == 0)
        return;
    line_t junk = P_Level().lines[0];
    junk.special = static_cast<short>(special);
    junk.tag = static_cast<short>(tag);
    spec_internal::bossAction = true;
    if (!P_UseSpecialLine(boss, &junk, 0))
        crossSpecialLine(&junk, 0, boss);
    spec_internal::bossAction = false;
}

static void crossSpecialLine(line_t* line, int side, mobj_t* thing)
{
    int ok;
    const bool boom = P_Rules().boom;

    //	Triggers that other things can activate
    if (!thing->player && !spec_internal::bossAction) {
        // Things that should NOT trigger specials...
        switch (thing->type) {
        case MT_ROCKET:
        case MT_PLASMA:
        case MT_BFG:
        case MT_TROOPSHOT:
        case MT_HEADSHOT:
        case MT_BRUISERSHOT:
            return;
            break;

        default:
            break;
        }
    }

    // Boom's generalized lines decide who may cross them themselves.
    if (boom && P_CrossGeneralizedLine(line, thing, spec_internal::bossAction))
        return;

    if (!thing->player && !spec_internal::bossAction) {
        ok = boom && P_BoomMonsterCrossable(line->special);
        switch (line->special) {
        case 39:  // TELEPORT TRIGGER
        case 97:  // TELEPORT RETRIGGER
        case 125: // TELEPORT MONSTERONLY TRIGGER
        case 126: // TELEPORT MONSTERONLY RETRIGGER
        case 4:   // RAISE DOOR
        case 10:  // PLAT DOWN-WAIT-UP-STAY TRIGGER
        case 88:  // PLAT DOWN-WAIT-UP-STAY RETRIGGER
            ok = 1;
            break;
        }
        if (!ok)
            return;
    }

    // UMAPINFO boss actions cannot teleport.
    if (spec_internal::bossAction && P_IsTeleportSpecial(line->special))
        return;

    if (boom && !P_CheckTag(line))
        return;


    // Note: could use some const's here.
    switch (line->special) {
        // TRIGGERS.
        // All from here to RETRIGGERS.
    case 2:
        // Open Door
        if (EV_DoDoor(line, open) || !boom)
            line->special = 0;
        break;

    case 3:
        // Close Door
        if (EV_DoDoor(line, close) || !boom)
            line->special = 0;
        break;

    case 4:
        // Raise Door
        if (EV_DoDoor(line, normal) || !boom)
            line->special = 0;
        break;

    case 5:
        // Raise Floor
        if (EV_DoFloor(line, raiseFloor) || !boom)
            line->special = 0;
        break;

    case 6:
        // Fast Ceiling Crush & Raise
        if (EV_DoCeiling(line, fastCrushAndRaise) || !boom)
            line->special = 0;
        break;

    case 8:
        // Build Stairs
        if (EV_BuildStairs(line, build8) || !boom)
            line->special = 0;
        break;

    case 10:
        // PlatDownWaitUp
        if (EV_DoPlat(line, downWaitUpStay, 0) || !boom)
            line->special = 0;
        break;

    case 12:
        // Light Turn On - brightest near
        EV_LightTurnOn(line, 0);
        line->special = 0;
        break;

    case 13:
        // Light Turn On 255
        EV_LightTurnOn(line, 255);
        line->special = 0;
        break;

    case 16:
        // Close Door 30
        if (EV_DoDoor(line, close30ThenOpen) || !boom)
            line->special = 0;
        break;

    case 17:
        // Start Light Strobing
        EV_StartLightStrobing(line);
        line->special = 0;
        break;

    case 19:
        // Lower Floor
        if (EV_DoFloor(line, lowerFloor) || !boom)
            line->special = 0;
        break;

    case 22:
        // Raise floor to nearest height and change texture
        if (EV_DoPlat(line, raiseToNearestAndChange, 0) || !boom)
            line->special = 0;
        break;

    case 25:
        // Ceiling Crush and Raise
        if (EV_DoCeiling(line, crushAndRaise) || !boom)
            line->special = 0;
        break;

    case 30:
        // Raise floor to shortest texture height
        //  on either side of lines.
        if (EV_DoFloor(line, raiseToTexture) || !boom)
            line->special = 0;
        break;

    case 35:
        // Lights Very Dark
        EV_LightTurnOn(line, 35);
        line->special = 0;
        break;

    case 36:
        // Lower Floor (TURBO)
        if (EV_DoFloor(line, turboLower) || !boom)
            line->special = 0;
        break;

    case 37:
        // LowerAndChange
        if (EV_DoFloor(line, lowerAndChange) || !boom)
            line->special = 0;
        break;

    case 38:
        // Lower Floor To Lowest
        if (EV_DoFloor(line, lowerFloorToLowest) || !boom)
            line->special = 0;
        break;

    case 39:
        // TELEPORT!
        if (EV_Teleport(line, side, thing) || !boom)
            line->special = 0;
        break;

    case 40:
        // RaiseCeilingLowerFloor
        if (boom) {
            // Boom only raises the ceiling here.
            if (EV_DoCeiling(line, raiseToHighest))
                line->special = 0;
            break;
        }
        EV_DoCeiling(line, raiseToHighest);
        EV_DoFloor(line, lowerFloorToLowest);
        line->special = 0;
        break;

    case 44:
        // Ceiling Crush
        if (EV_DoCeiling(line, lowerAndCrush) || !boom)
            line->special = 0;
        break;

    case 52:
        // EXIT!
        G_ExitLevel();
        break;

    case 53:
        // Perpetual Platform Raise
        if (EV_DoPlat(line, perpetualRaise, 0) || !boom)
            line->special = 0;
        break;

    case 54:
        // Platform Stop
        EV_StopPlat(line);
        line->special = 0;
        break;

    case 56:
        // Raise Floor Crush
        if (EV_DoFloor(line, raiseFloorCrush) || !boom)
            line->special = 0;
        break;

    case 57:
        // Ceiling Crush Stop
        if (EV_CeilingCrushStop(line) || !boom)
            line->special = 0;
        break;

    case 58:
        // Raise Floor 24
        if (EV_DoFloor(line, raiseFloor24) || !boom)
            line->special = 0;
        break;

    case 59:
        // Raise Floor 24 And Change
        if (EV_DoFloor(line, raiseFloor24AndChange) || !boom)
            line->special = 0;
        break;

    case 104:
        // Turn lights off in sector(tag)
        EV_TurnTagLightsOff(line);
        line->special = 0;
        break;

    case 108:
        // Blazing Door Raise (faster than TURBO!)
        if (EV_DoDoor(line, blazeRaise) || !boom)
            line->special = 0;
        break;

    case 109:
        // Blazing Door Open (faster than TURBO!)
        if (EV_DoDoor(line, blazeOpen) || !boom)
            line->special = 0;
        break;

    case 100:
        // Build Stairs Turbo 16
        if (EV_BuildStairs(line, turbo16) || !boom)
            line->special = 0;
        break;

    case 110:
        // Blazing Door Close (faster than TURBO!)
        if (EV_DoDoor(line, blazeClose) || !boom)
            line->special = 0;
        break;

    case 119:
        // Raise floor to nearest surr. floor
        if (EV_DoFloor(line, raiseFloorToNearest) || !boom)
            line->special = 0;
        break;

    case 121:
        // Blazing PlatDownWaitUpStay
        if (EV_DoPlat(line, blazeDWUS, 0) || !boom)
            line->special = 0;
        break;

    case 124:
        // Secret EXIT
        G_SecretExitLevel();
        break;

    case 125:
        // TELEPORT MonsterONLY
        if (!thing->player) {
            if (EV_Teleport(line, side, thing) || !boom)
                line->special = 0;
        }
        break;

    case 130:
        // Raise Floor Turbo
        if (EV_DoFloor(line, raiseFloorTurbo) || !boom)
            line->special = 0;
        break;

    case 141:
        // Silent Ceiling Crush & Raise
        if (EV_DoCeiling(line, silentCrushAndRaise) || !boom)
            line->special = 0;
        break;

        // RETRIGGERS.  All from here till end.
    case 72:
        // Ceiling Crush
        EV_DoCeiling(line, lowerAndCrush);
        break;

    case 73:
        // Ceiling Crush and Raise
        EV_DoCeiling(line, crushAndRaise);
        break;

    case 74:
        // Ceiling Crush Stop
        EV_CeilingCrushStop(line);
        break;

    case 75:
        // Close Door
        EV_DoDoor(line, close);
        break;

    case 76:
        // Close Door 30
        EV_DoDoor(line, close30ThenOpen);
        break;

    case 77:
        // Fast Ceiling Crush & Raise
        EV_DoCeiling(line, fastCrushAndRaise);
        break;

    case 79:
        // Lights Very Dark
        EV_LightTurnOn(line, 35);
        break;

    case 80:
        // Light Turn On - brightest near
        EV_LightTurnOn(line, 0);
        break;

    case 81:
        // Light Turn On 255
        EV_LightTurnOn(line, 255);
        break;

    case 82:
        // Lower Floor To Lowest
        EV_DoFloor(line, lowerFloorToLowest);
        break;

    case 83:
        // Lower Floor
        EV_DoFloor(line, lowerFloor);
        break;

    case 84:
        // LowerAndChange
        EV_DoFloor(line, lowerAndChange);
        break;

    case 86:
        // Open Door
        EV_DoDoor(line, open);
        break;

    case 87:
        // Perpetual Platform Raise
        EV_DoPlat(line, perpetualRaise, 0);
        break;

    case 88:
        // PlatDownWaitUp
        EV_DoPlat(line, downWaitUpStay, 0);
        break;

    case 89:
        // Platform Stop
        EV_StopPlat(line);
        break;

    case 90:
        // Raise Door
        EV_DoDoor(line, normal);
        break;

    case 91:
        // Raise Floor
        EV_DoFloor(line, raiseFloor);
        break;

    case 92:
        // Raise Floor 24
        EV_DoFloor(line, raiseFloor24);
        break;

    case 93:
        // Raise Floor 24 And Change
        EV_DoFloor(line, raiseFloor24AndChange);
        break;

    case 94:
        // Raise Floor Crush
        EV_DoFloor(line, raiseFloorCrush);
        break;

    case 95:
        // Raise floor to nearest height
        // and change texture.
        EV_DoPlat(line, raiseToNearestAndChange, 0);
        break;

    case 96:
        // Raise floor to shortest texture height
        // on either side of lines.
        EV_DoFloor(line, raiseToTexture);
        break;

    case 97:
        // TELEPORT!
        EV_Teleport(line, side, thing);
        break;

    case 98:
        // Lower Floor (TURBO)
        EV_DoFloor(line, turboLower);
        break;

    case 105:
        // Blazing Door Raise (faster than TURBO!)
        EV_DoDoor(line, blazeRaise);
        break;

    case 106:
        // Blazing Door Open (faster than TURBO!)
        EV_DoDoor(line, blazeOpen);
        break;

    case 107:
        // Blazing Door Close (faster than TURBO!)
        EV_DoDoor(line, blazeClose);
        break;

    case 120:
        // Blazing PlatDownWaitUpStay.
        EV_DoPlat(line, blazeDWUS, 0);
        break;

    case 126:
        // TELEPORT MonsterONLY.
        if (!thing->player)
            EV_Teleport(line, side, thing);
        break;

    case 128:
        // Raise To Nearest Floor
        EV_DoFloor(line, raiseFloorToNearest);
        break;

    case 129:
        // Raise Floor Turbo
        EV_DoFloor(line, raiseFloorTurbo);
        break;

    default:
        if (boom)
            P_BoomCrossLine(line, side, thing);
        break;
    }
}


//
// P_ShootSpecialLine - IMPACT SPECIALS
// Called when a thing shoots a special line.
//
void P_ShootSpecialLine(mobj_t* thing, line_t* line)
{
    int ok;

    if (P_Rules().boom && P_IsGeneralized(line->special)) {
        P_ShootGeneralizedLine(line, thing);
        return;
    }

    //	Impacts that other things can activate.
    if (!thing->player) {
        ok = 0;
        switch (line->special) {
        case 46:
            // OPEN DOOR IMPACT
            ok = 1;
            break;
        }
        if (!ok)
            return;
    }

    if (P_Rules().boom && !P_CheckTag(line))
        return;

    switch (line->special) {
    case 24:
        // RAISE FLOOR
        if (EV_DoFloor(line, raiseFloor) || !P_Rules().boom)
            P_ChangeSwitchTexture(line, 0);
        break;

    case 46:
        // OPEN DOOR
        EV_DoDoor(line, open);
        P_ChangeSwitchTexture(line, 1);
        break;

    case 47:
        // RAISE FLOOR NEAR AND CHANGE
        if (EV_DoPlat(line, raiseToNearestAndChange, 0) || !P_Rules().boom)
            P_ChangeSwitchTexture(line, 0);
        break;

    default:
        if (P_Rules().boom)
            P_BoomShootLine(line, thing);
        break;
    }
}


//
// P_PlayerInSpecialSector
// Called every tic frame
//  that the player origin is in a special sector
//
void P_PlayerInSpecialSector(player_t* player)
{
    sector_t* sector;

    sector = player->mo->subsector->sector;

    // Falling, not all the way down yet?
    if (player->mo->z != sector->floorheight)
        return;

    if (sector->special >= 32 && P_Rules().mbf21 && (sector->special & DEATH_MASK)) {
        // MBF21's instant death: unless protected, everyone, or everyone
        // and the level ends.
        switch ((sector->special & DAMAGE_MASK) >> DAMAGE_SHIFT) {
        case 0:
            if (!player->powers[pw_invulnerability] && !player->powers[pw_ironfeet])
                P_DamageMobj(player->mo, nullptr, nullptr, 10000);
            break;
        case 1:
            P_DamageMobj(player->mo, nullptr, nullptr, 10000);
            break;
        default:
            for (int i = 0; i < MAXPLAYERS; i++)
                if (G_Session().playeringame[i])
                    P_DamageMobj(players[i].mo, nullptr, nullptr, 10000);
            if (((sector->special & DAMAGE_MASK) >> DAMAGE_SHIFT) == 2)
                G_ExitLevel();
            else
                G_SecretExitLevel();
            break;
        }
    } else if (sector->special >= 32) {
        // Boom's sector types: damage and secret bits (friction and wind
        // are their own thinkers').
        switch ((sector->special & DAMAGE_MASK) >> DAMAGE_SHIFT) {
        case 1:
            if (!player->powers[pw_ironfeet] && !(P_LevelState().leveltime & 0x1f))
                P_DamageMobj(player->mo, nullptr, nullptr, 5);
            break;
        case 2:
            if (!player->powers[pw_ironfeet] && !(P_LevelState().leveltime & 0x1f))
                P_DamageMobj(player->mo, nullptr, nullptr, 10);
            break;
        case 3:
            if (!player->powers[pw_ironfeet] || (P_Random() < 5)) {
                if (!(P_LevelState().leveltime & 0x1f))
                    P_DamageMobj(player->mo, nullptr, nullptr, 20);
            }
            break;
        default:
            break;
        }
    }
    if (sector->special >= 32) {
        if (sector->special & SECRET_MASK) {
            player->secretcount++;
            sector->special &= ~SECRET_MASK;
            if (sector->special < 32)
                sector->special = 0; // nothing special left
        }
        return;
    }

    // Has hitten ground.
    switch (sector->special) {
    case 5:
        // HELLSLIME DAMAGE
        if (!player->powers[pw_ironfeet])
            if (!(P_LevelState().leveltime & 0x1f))
                P_DamageMobj(player->mo, nullptr, nullptr, 10);
        break;

    case 7:
        // NUKAGE DAMAGE
        if (!player->powers[pw_ironfeet])
            if (!(P_LevelState().leveltime & 0x1f))
                P_DamageMobj(player->mo, nullptr, nullptr, 5);
        break;

    case 16:
        // SUPER HELLSLIME DAMAGE
    case 4:
        // STROBE HURT
        if (!player->powers[pw_ironfeet] || (P_Random() < 5)) {
            if (!(P_LevelState().leveltime & 0x1f))
                P_DamageMobj(player->mo, nullptr, nullptr, 20);
        }
        break;

    case 9:
        // SECRET SECTOR
        player->secretcount++;
        sector->special = 0;
        break;

    case 11:
        // EXIT SUPER DAMAGE! (for E1M8 finale)
        player->cheats &= ~CF_GODMODE;

        if (!(P_LevelState().leveltime & 0x1f))
            P_DamageMobj(player->mo, nullptr, nullptr, 20);

        if (player->health <= 10)
            G_ExitLevel();
        break;

    default:
        // Unknown: nothing (the original games stop with an error).
        break;
    };
}


//
// P_UpdateSpecials
// Animate planes, scroll walls, etc.
//
static boolean levelTimer;
static int levelTimeCount;

void P_UpdateSpecials()
{
    anim_t* anim;
    int pic;
    int i;
    line_t* line;

    R_SkyTicker(); // (ID24's fire skies: how the sky looks, not play)


    //	LEVEL TIMER
    if (levelTimer == true) {
        levelTimeCount--;
        if (!levelTimeCount)
            G_ExitLevel();
    }

    //	ANIMATE FLATS AND TEXTURES GLOBALLY
    for (anim = anims; anim < lastanim; anim++) {
        for (i = anim->basepic; i < anim->basepic + anim->numpics; i++) {
            pic = anim->basepic + ((P_LevelState().leveltime / anim->speed + i) % anim->numpics);
            if (anim->istexture)
                R_Data().texturetranslation[i] = pic;
            else
                R_Data().flattranslation[i] = pic;
        }
    }


    //	ANIMATE LINE SPECIALS
    for (i = 0; i < numlinespecials; i++) {
        line = linespeciallist[i];
        switch (line->special) {
        case 48:
            // EFFECT FIRSTCOL SCROLL +
            P_Level().sides[line->sidenum[0]].textureoffset += FRACUNIT;
            break;
        }
    }


    //	DO BUTTONS
    for (i = 0; i < MAXBUTTONS; i++)
        if (buttonlist[i].btimer) {
            buttonlist[i].btimer--;
            if (!buttonlist[i].btimer) {
                switch (buttonlist[i].where) {
                case top:
                    P_Level().sides[buttonlist[i].line->sidenum[0]].toptexture =
                        buttonlist[i].btexture;
                    break;

                case middle:
                    P_Level().sides[buttonlist[i].line->sidenum[0]].midtexture =
                        buttonlist[i].btexture;
                    break;

                case bottom:
                    P_Level().sides[buttonlist[i].line->sidenum[0]].bottomtexture =
                        buttonlist[i].btexture;
                    break;
                }
                S_StartSound(buttonlist[i].soundorg, sfx_swtchn);
                memset(&buttonlist[i], 0, sizeof(button_t));
            }
        }
}


//
// Special Stuff that can not be categorized
//
int EV_DoDonut(line_t* line)
{
    sector_t* s1;
    sector_t* s2;
    sector_t* s3;
    int secnum;
    int rtn;
    int i;
    floormove_t* floor;

    secnum = -1;
    rtn = 0;
    while ((secnum = P_FindSectorFromLineTag(line, secnum)) >= 0) {
        s1 = &P_Level().sectors[secnum];

        // ALREADY MOVING?  IF SO, KEEP GOING...
        if (P_FloorData(s1))
            continue;

        const bool boom = P_Rules().boom;
        s2 = getNextSector(s1->lines[0], s1);
        if (!s2)
            continue; // no pool around it (the original games crash)
        if (boom && P_FloorData(s2))
            continue; // Boom: the pool is already moving

        if (!boom)
            rtn = 1;
        for (i = 0; i < s2->linecount; i++) {
            if (boom) {
                if (!s2->lines[i]->backsector || s2->lines[i]->backsector == s1)
                    continue;
                rtn = 1;
            } else if (((!s2->lines[i]->flags) & ML_TWOSIDED) || (s2->lines[i]->backsector == s1)) {
                // Vanilla precedence quirk kept for demo compatibility.
                continue;
            }
            s3 = s2->lines[i]->backsector;

            //	Spawn rising slime
            floor = Z_New<floormove_t>(PU_LEVSPEC);
            P_AddThinker(&floor->thinker);
            P_FloorData(s2) = floor;
            floor->thinker.start<floormove_t>();
            floor->type = donutRaise;
            floor->crush = false;
            floor->direction = 1;
            floor->sector = s2;
            floor->speed = FLOORSPEED / 2;
            floor->texture = s3->floorpic;
            floor->newspecial = 0;
            floor->floordestheight = s3->floorheight;

            //	Spawn lowering donut-hole
            floor = Z_New<floormove_t>(PU_LEVSPEC);
            P_AddThinker(&floor->thinker);
            P_FloorData(s1) = floor;
            floor->thinker.start<floormove_t>();
            floor->type = lowerFloor;
            floor->crush = false;
            floor->direction = -1;
            floor->sector = s1;
            floor->speed = FLOORSPEED / 2;
            floor->floordestheight = s3->floorheight;
            break;
        }
    }
    return rtn;
}


//
// SPECIAL SPAWNING
//

//
// P_SpawnSpecials
// After the map has been loaded, scan for specials
//  that spawn thinkers
//


// Parses command line parameters.
void P_SpawnSpecials()
{
    sector_t* sector;
    int i;
    int episode;

    episode = 1;
    if (W_CheckNumForName("texture2") >= 0)
        episode = 2;


    // See if -TIMER needs to be used (-avg's 20 minutes too; a network
    // game's, the server's).
    levelTimer = false;
    if (D_Options().timelimit > 0 && G_Session().deathmatch) {
        levelTimer = true;
        levelTimeCount = D_Options().timelimit * 60 * TICRATE;
    }

    //	Init special SECTORs.
    const bool boom = P_Rules().boom;
    sector = P_Level().sectors;
    for (i = 0; i < P_Level().sectors.size(); i++, sector++) {
        if (!sector->special)
            continue;

        if (sector->special & SECRET_MASK)
            P_EditLevelState().totalsecret++; // Boom's secret bit

        // Boom: the low five bits are the original types.
        switch (boom ? sector->special & 31 : sector->special) {
        case 1:
            // FLICKERING LIGHTS
            P_SpawnLightFlash(sector);
            break;

        case 2:
            // STROBE FAST
            P_SpawnStrobeFlash(sector, FASTDARK, 0);
            break;

        case 3:
            // STROBE SLOW
            P_SpawnStrobeFlash(sector, SLOWDARK, 0);
            break;

        case 4:
            // STROBE FAST/DEATH SLIME
            P_SpawnStrobeFlash(sector, FASTDARK, 0);
            if (boom)
                sector->special |= 3 << DAMAGE_SHIFT; // as damage bits
            else
                sector->special = 4;
            break;

        case 8:
            // GLOWING LIGHT
            P_SpawnGlowingLight(sector);
            break;
        case 9:
            // SECRET SECTOR (Boom: only as the whole type)
            if (sector->special < 32)
                P_EditLevelState().totalsecret++;
            break;

        case 10:
            // DOOR CLOSE IN 30 SECONDS
            P_SpawnDoorCloseIn30(sector);
            break;

        case 12:
            // SYNC STROBE SLOW
            P_SpawnStrobeFlash(sector, SLOWDARK, 1);
            break;

        case 13:
            // SYNC STROBE FAST
            P_SpawnStrobeFlash(sector, FASTDARK, 1);
            break;

        case 14:
            // DOOR RAISE IN 5 MINUTES
            P_SpawnDoorRaiseIn5Mins(sector, i);
            break;

        case 17:
            P_SpawnFireFlicker(sector);
            break;
        }
    }


    //	Init line EFFECTs (Boom's scrollers move Boom maps' walls)
    numlinespecials = 0;
    for (i = 0; i < P_Level().lines.size() && !boom; i++) {
        switch (P_Level().lines[i].special) {
        case 48:
            // EFFECT FIRSTCOL SCROLL+
            if (numlinespecials == static_cast<int>(linespeciallist.size()))
                linespeciallist.push_back(nullptr);
            linespeciallist[numlinespecials] = &P_Level().lines[i];
            numlinespecials++;
            break;
        }
    }


    //	Init other misc stuff
    activeceilings.clear();
    activeplats.clear();

    if (boom) {
        P_SpawnBoomEffects();
        P_SpawnBoomTransfers();
    }

    for (i = 0; i < MAXBUTTONS; i++)
        memset(&buttonlist[i], 0, sizeof(button_t));

    // UNUSED: no horizonal sliders.
    //	P_InitSlidingDoorFrames();
}

// A game's, gone with it (core/per_game.h).
PER_GAME(spec_internal::bossAction, levelTimer, levelTimeCount, numlinespecials, anims, g_anims,
         animdefs, lastanim);
PER_GAME_REMADE([] { std::vector<line_t*>(MAXLINEANIMS).swap(linespeciallist); });

} // namespace engine
