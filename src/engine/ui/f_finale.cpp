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
//	Game completion, final screen animation.
//
//-----------------------------------------------------------------------------


#include <cctype>
#include <vector>
#include <string>
#include <algorithm>

// Functions.
#include "game/d_deh.h"
#include "core/per_game.h"
#include "game/g_game.h"
#include "game/g_mapinfo.h"
#include "core/m_json.h"
#include "sys/i_system.h"
#include "core/m_swap.h"
#include "core/z_zone.h"
#include "render/v_video.h"
#include "wad/w_wad.h"
#include "sound/s_sound.h"

// Data.
#include "core/dstrings.h"
#include "core/sounds.h"

#include "core/doomstat.h"
#include "render/r_state.h"
#include "ui/hu_stuff.h"
#include "game/g_session.h"
#include "ui/am_map.h"

namespace engine {


// ?
//#include "core/doomstat.h"
//#include "render/r_local.h"
//#include "ui/f_finale.h"

// Stage of animation:
//  0 = text, 1 = art screen, 2 = character cast
static int finalestage;

static int finalecount;

constexpr auto TEXTSPEED = 3;
constexpr auto TEXTWAIT = 250;

static const char* e1text = E1TEXT;
static const char* e2text = E2TEXT;
static const char* e3text = E3TEXT;
static const char* e4text = E4TEXT;

static const char* c1text = C1TEXT;
static const char* c2text = C2TEXT;
static const char* c3text = C3TEXT;
static const char* c4text = C4TEXT;
static const char* c5text = C5TEXT;
static const char* c6text = C6TEXT;

static const char* p1text = P1TEXT;
static const char* p2text = P2TEXT;
static const char* p3text = P3TEXT;
static const char* p4text = P4TEXT;
static const char* p5text = P5TEXT;
static const char* p6text = P6TEXT;

static const char* t1text = T1TEXT;
static const char* t2text = T2TEXT;
static const char* t3text = T3TEXT;
static const char* t4text = T4TEXT;
static const char* t5text = T5TEXT;
static const char* t6text = T6TEXT;

static const char* finaletext;
static const char* finaleflat;

// UMAPINFO's finale for the map just finished (null: the original game's),
// how the game ends after its text, and the end screen being shown.
static const MapInfo* finaleInfo;
static MapEnding finaleEnding = MapEnding::Default;
enum class EndArt
{
    Episode, // the original game's for the episode
    Picture, // UMAPINFO's endpic
    Bunny,
};
static EndArt endArt = EndArt::Episode;
static std::string endPicture; // EndArt::Picture's, from an ID24 finale

// ID24's finale lumps (UMAPINFO endfinale; Legacy of Rust's XFINALE1): a
// picture, the bunny scroller, or a cast call of its own (finalestage 3):
// each monster plays its alive frames until a button kills it, then its
// death frames, then the next comes on.
namespace {

struct CustomCastFrame
{
    std::string lump; // a sprite frame
    bool flipped = false;
    int tics = 1;
    int sound = 0;
};

struct CustomCastMember
{
    std::string name;
    int alertSound = 0;
    std::vector<CustomCastFrame> alive;
    std::vector<CustomCastFrame> death;
};

struct CustomFinale
{
    int type = 0; // 0 picture, 1 bunny scroller, 2 cast call
    std::string music;
    bool musicLoops = true;
    std::string background;
    bool doNextMap = false;
    std::vector<CustomCastMember> cast;
};

CustomFinale customFinale;
std::size_t customMember = 0;
std::size_t customFrame = 0;
bool customAlive = true;
int customTics = 0;

std::vector<CustomCastFrame> readCastFrames(const JsonValue& list)
{
    std::vector<CustomCastFrame> frames;
    for (const JsonValue& f : list.array) {
        CustomCastFrame frame;
        frame.lump = f.stringOr("lump");
        frame.flipped = f["flipped"].boolean;
        frame.tics = std::max(1, static_cast<int>(f.numberOr("duration", 0) * TICRATE));
        frame.sound = static_cast<int>(f.numberOr("sound", 0));
        if (!frame.lump.empty())
            frames.push_back(frame);
    }
    return frames;
}

bool readCustomFinale(const char* lumpName)
{
    customFinale = CustomFinale{};
    const int lump = W_CheckNumForName(lumpName);
    if (lump < 0)
        return false;
    std::vector<char> text(static_cast<std::size_t>(W_LumpLength(lump)));
    W_ReadLump(lump, text.data());
    JsonValue root;
    std::string error;
    if (!M_ParseJson(text.data(), text.size(), root, error) || root.stringOr("type") != "finale") {
        I_Printf("%.8s: not a finale lump %s\n", lumpName, error.c_str());
        return false;
    }
    const JsonValue& data = root["data"];
    customFinale.type = static_cast<int>(data.numberOr("type", 0));
    customFinale.music = data.stringOr("music");
    customFinale.musicLoops = !data["musicloops"].isNull() ? data["musicloops"].boolean : true;
    customFinale.background = data.stringOr("background");
    customFinale.doNextMap = data["donextmap"].boolean;
    for (const JsonValue& m : data["castrollcall"]["castanims"].array) {
        CustomCastMember member;
        // The re-release's own text names (ID24_CC_GHOUL): its English.
        const std::string name = m.stringOr("name");
        const char* named = DEH_StringNamed(name.c_str());
        member.name = named ? named : name.rfind("ID24_CC_", 0) == 0 ? name.substr(8) : name;
        member.alertSound = static_cast<int>(m.numberOr("alertsound", 0));
        member.alive = readCastFrames(m["aliveframes"]);
        member.death = readCastFrames(m["deathframes"]);
        if (!member.alive.empty())
            customFinale.cast.push_back(std::move(member));
    }
    return customFinale.type != 2 || !customFinale.cast.empty();
}

void customSound(int sound)
{
    if (sound > 0 && sound < numsfx)
        S_StartSound(nullptr, sound);
}

void customFrameStart()
{
    const CustomCastMember& m = customFinale.cast[customMember];
    const CustomCastFrame& f = (customAlive ? m.alive : m.death)[customFrame];
    customTics = f.tics;
    customSound(f.sound);
}

void customMemberStart(std::size_t member)
{
    customMember = member;
    customFrame = 0;
    customAlive = true;
    customSound(customFinale.cast[member].alertSound);
    customFrameStart();
}

void customCastTicker()
{
    if (--customTics > 0)
        return;
    const CustomCastMember& m = customFinale.cast[customMember];
    const std::vector<CustomCastFrame>& frames = customAlive ? m.alive : m.death;
    if (customFrame + 1 < frames.size()) {
        ++customFrame;
    } else if (customAlive) {
        customFrame = 0; // alive frames loop
    } else {
        // Dead: the next one, or after the last the next map (donextmap)
        // or the first again.
        if (customMember + 1 == customFinale.cast.size() && customFinale.doNextMap) {
            G_EditSession().gameaction = ga_worlddone;
            return;
        }
        customMemberStart((customMember + 1) % customFinale.cast.size());
        return;
    }
    customFrameStart();
}

} // namespace

static void F_StartCast();
static void F_CastTicker();
static boolean F_CastResponder(event_t* ev);
static void F_CastDrawer();

// Doom II, Plutonia or TNT version of an intermission text.
static const char* F_MissionText(const char* doom2, const char* plutonia, const char* tnt)
{
    if (D_Game().gamemission == pack_plut)
        return plutonia;
    if (D_Game().gamemission == pack_tnt)
        return tnt;
    return doom2;
}

//
// F_StartFinale
//
void F_StartFinale()
{
    G_EditSession().gameaction = ga_nothing;
    G_EditSession().gamestate = GS_FINALE;
    G_EditSession().viewactive = false;
    AM_Hide();
    finaletext = "";
    finaleflat = nullptr;
    finaleInfo = nullptr;
    finaleEnding = MapEnding::Default;
    endArt = EndArt::Episode;

    // Okay - IWAD dependend stuff.
    // This has been changed severly, and
    //  some stuff might have changed in the process.
    switch (D_Game().gamemode) {
    // DOOM 1 - E1, E3 or E4, but each nine missions
    case shareware:
    case registered:
    case retail: {
        S_ChangeMusic(mus_victor, true);

        switch (G_Session().gameepisode) {
        case 1:
            finaleflat = "FLOOR4_8";
            finaletext = e1text;
            break;
        case 2:
            finaleflat = "SFLR6_1";
            finaletext = e2text;
            break;
        case 3:
            finaleflat = "MFLR8_4";
            finaletext = e3text;
            break;
        case 4:
            finaleflat = "MFLR8_3";
            finaletext = e4text;
            break;
        default:
            // Ouch.
            break;
        }
        break;
    }

    // DOOM II and missions packs with E1, M34
    case commercial: {
        S_ChangeMusic(mus_read_m, true);

        switch (G_Session().gamemap) {
        case 6:
            finaleflat = "SLIME16";
            finaletext = F_MissionText(c1text, p1text, t1text);
            break;
        case 11:
            finaleflat = "RROCK14";
            finaletext = F_MissionText(c2text, p2text, t2text);
            break;
        case 20:
            finaleflat = "RROCK07";
            finaletext = F_MissionText(c3text, p3text, t3text);
            break;
        case 30:
            finaleflat = "RROCK17";
            finaletext = F_MissionText(c4text, p4text, t4text);
            break;
        case 15:
            finaleflat = "RROCK13";
            finaletext = F_MissionText(c5text, p5text, t5text);
            break;
        case 31:
            finaleflat = "RROCK19";
            finaletext = F_MissionText(c6text, p6text, t6text);
            break;
        default:
            // Ouch.
            break;
        }
        break;
    }


    // Indeterminate.
    default:
        S_ChangeMusic(mus_read_m, true);
        finaleflat = "F_SKY1"; // Not used anywhere else.
        finaletext = c1text;   // FIXME - other text, music?
        break;
    }

    // As a patch has them.
    finaletext = DEH_String(finaletext);
    finaleflat = DEH_String(finaleflat ? finaleflat : "FLOOR4_8");

    // UMAPINFO: the map's own story (its secret exit's, after one), backdrop
    // and music, and how the game ends after it.
    if (const MapInfo* info = G_MapInfo(G_Session().gameepisode, G_Session().gamemap)) {
        const bool secret = G_SecretExit();
        const std::string& text = secret ? info->interTextSecret : info->interText;
        const MapEnding ending = secret ? MapEnding::None : G_MapEnding(info);
        const bool cleared = secret ? info->interTextSecretClear : info->interTextClear;
        if (!text.empty() || cleared || ending != MapEnding::Default) {
            finaleInfo = info;
            finaleEnding = ending;
            finaletext = text.c_str();
            if (!info->interBackdrop.empty() && W_CheckNumForName(info->interBackdrop.c_str()) >= 0)
                finaleflat = info->interBackdrop.c_str();
            if (!info->interMusic.empty())
                S_ChangeMusicLump(info->interMusic.c_str(), true);
        }
    }

    finalestage = 0;
    finalecount = 0;
}


boolean F_Responder(event_t* event)
{
    if (finalestage == 2)
        return F_CastResponder(event);
    if (finalestage == 3) {
        if (event->type != ev_keydown)
            return false;
        if (customAlive && !customFinale.cast[customMember].death.empty()) {
            customAlive = false;
            customFrame = 0;
            customFrameStart();
        }
        return true;
    }

    return false;
}


//
// F_Ticker
//
// UMAPINFO's finale: its text is done; on to its ending, or the next map.
static void F_TextDone()
{
    MapEnding ending = finaleEnding;
    if (ending == MapEnding::Default) // the original game ends at ExM8 and MAP30
        ending =
            (D_Game().gamemode == commercial ? G_Session().gamemap == 30 : G_Session().gamemap == 8)
                ? MapEnding::Game
                : MapEnding::None;
    switch (ending) {
    case MapEnding::None:
    case MapEnding::Default:
        G_EditSession().gameaction = ga_worlddone;
        return;
    case MapEnding::Cast:
        F_StartCast();
        return;
    case MapEnding::Custom:
        if (!readCustomFinale(finaleInfo->endFinale.c_str())) {
            G_EditSession().gameaction = ga_worlddone;
            return;
        }
        if (!customFinale.music.empty())
            S_ChangeMusicLump(customFinale.music.c_str(), customFinale.musicLoops);
        if (customFinale.type == 2) {
            finalestage = 3;
            finalecount = 0;
            G_EditSession().wipegamestate = -1;
            customMemberStart(0);
            return;
        }
        if (customFinale.type == 1) {
            endArt = EndArt::Bunny;
        } else {
            endArt = EndArt::Picture;
            endPicture = customFinale.background;
        }
        break;
    case MapEnding::Game:
        if (D_Game().gamemode == commercial) {
            F_StartCast();
            return;
        }
        endArt = EndArt::Episode;
        break;
    case MapEnding::Picture:
        endArt = EndArt::Picture;
        endPicture = finaleInfo->endPic;
        break;
    case MapEnding::Bunny:
        endArt = EndArt::Bunny;
        S_StartMusic(mus_bunny);
        break;
    }
    finalecount = 0;
    finalestage = 1;
    G_EditSession().wipegamestate = -1; // force a wipe
    if (endArt == EndArt::Episode && G_Session().gameepisode == 3)
        S_StartMusic(mus_bunny);
}

void F_Ticker()
{
    int i;

    if (finaleInfo) {
        finalecount++;
        if (finalestage == 2) {
            F_CastTicker();
            return;
        }
        if (finalestage == 3) {
            customCastTicker();
            return;
        }
        if (finalestage != 0)
            return;
        // Doom II's texts wait for a button, Doom's for their reading time.
        bool done = !*finaletext;
        if (D_Game().gamemode == commercial) {
            for (i = 0; i < MAXPLAYERS; i++)
                if (players[i].cmd.buttons)
                    break;
            done = done || (finalecount > 50 && i < MAXPLAYERS);
        } else
            done =
                done || finalecount > static_cast<int>(strlen(finaletext)) * TEXTSPEED + TEXTWAIT;
        if (done)
            F_TextDone();
        return;
    }

    // check for skipping
    if ((D_Game().gamemode == commercial) && (finalecount > 50)) {
        // go on to the next level
        for (i = 0; i < MAXPLAYERS; i++)
            if (players[i].cmd.buttons)
                break;

        if (i < MAXPLAYERS) {
            if (G_Session().gamemap == 30)
                F_StartCast();
            else
                G_EditSession().gameaction = ga_worlddone;
        }
    }

    // advance animation
    finalecount++;

    if (finalestage == 2) {
        F_CastTicker();
        return;
    }

    if (D_Game().gamemode == commercial)
        return;

    if (!finalestage && finalecount > strlen(finaletext) * TEXTSPEED + TEXTWAIT) {
        finalecount = 0;
        finalestage = 1;
        G_EditSession().wipegamestate = -1; // force a wipe
        if (G_Session().gameepisode == 3)
            S_StartMusic(mus_bunny);
    }
}


//
// F_TextWrite
//


static void F_TextWrite()
{
    byte* src;
    byte* dest;

    int x, y, w;
    int count;
    const char* ch;
    int c;
    int cx;
    int cy;

    // erase the entire screen to a tiled background: a 64x64 flat, or
    // (UMAPINFO's interbackdrop) a full-screen picture
    if (W_LumpLength(W_GetNumForName(finaleflat)) != 64 * 64) {
        V_DrawPatch(0, 0, 0, W_CacheLumpNameAs<patch_t>(finaleflat, PU_CACHE));
        V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT);
        src = nullptr;
    } else
        src = W_CacheLumpNameAs<byte>(finaleflat, PU_CACHE);
    dest = screens[0];

    for (y = 0; src && y < SCREENHEIGHT; y++) {
        for (x = 0; x < SCREENWIDTH / 64; x++) {
            memcpy(dest, src + ((y & 63) << 6), 64);
            dest += 64;
        }
        if (SCREENWIDTH & 63) {
            memcpy(dest, src + ((y & 63) << 6), SCREENWIDTH & 63);
            dest += (SCREENWIDTH & 63);
        }
        dest += SCREENPITCH - SCREENWIDTH; // (the row's rest, not shown)
    }

    V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT);

    // draw some of the text onto the screen
    cx = 10;
    cy = 10;
    ch = finaletext;

    count = (finalecount - 10) / TEXTSPEED;
    if (count < 0)
        count = 0;
    for (; count; count--) {
        c = *ch++;
        if (!c)
            break;
        if (c == '\n') {
            cx = 10;
            cy += 11;
            continue;
        }

        c = toupper(c) - HU_FONTSTART;
        if (c < 0 || c > HU_FONTSIZE) {
            cx += 4;
            continue;
        }

        w = SHORT(HU_FontChar(c)->width);
        if (cx + w > ORIGWIDTH)
            break;
        V_DrawPatch(cx, cy, 0, HU_FontChar(c));
        cx += w;
    }
}

//
// Final DOOM 2 animation
// Casting by id Software.
//   in order of appearance
//
struct castinfo_t
{
    const char* name;
    mobjtype_t type;
};

static castinfo_t castorder[] = {
    {CC_ZOMBIE, MT_POSSESSED}, {CC_SHOTGUN, MT_SHOTGUY}, {CC_HEAVY, MT_CHAINGUY},
    {CC_IMP, MT_TROOP},        {CC_DEMON, MT_SERGEANT},  {CC_LOST, MT_SKULL},
    {CC_CACO, MT_HEAD},        {CC_HELL, MT_KNIGHT},     {CC_BARON, MT_BRUISER},
    {CC_ARACH, MT_BABY},       {CC_PAIN, MT_PAIN},       {CC_REVEN, MT_UNDEAD},
    {CC_MANCU, MT_FATSO},      {CC_ARCH, MT_VILE},       {CC_SPIDER, MT_SPIDER},
    {CC_CYBER, MT_CYBORG},     {CC_HERO, MT_PLAYER},

    {nullptr, MT_PLAYER}};

static int castnum;
static int casttics;
static const state_t* caststate;
static boolean castdeath;
static int castframes;
static int castonmelee;
static boolean castattacking;


//
// F_StartCast
//


static void F_StartCast()
{
    G_EditSession().wipegamestate = -1; // force a screen wipe
    castnum = 0;
    caststate = &states[mobjinfo[castorder[castnum].type].seestate];
    casttics = caststate->tics;
    castdeath = false;
    finalestage = 2;
    castframes = 0;
    castonmelee = 0;
    castattacking = false;
    S_ChangeMusic(mus_evil, true);
}


//
// F_CastTicker
//
static void F_CastTicker()
{
    int st;
    int sfx;

    if (--casttics > 0)
        return; // not time to change state yet

    if (caststate->tics == -1 || caststate->nextstate == S_NULL) {
        // switch from deathstate to next monster
        castnum++;
        castdeath = false;
        if (castorder[castnum].name == nullptr)
            castnum = 0;
        if (mobjinfo[castorder[castnum].type].seesound)
            S_StartSound(nullptr, mobjinfo[castorder[castnum].type].seesound);
        caststate = &states[mobjinfo[castorder[castnum].type].seestate];
        castframes = 0;
    } else {
        // just advance to next state in animation
        if (caststate == &states[S_PLAY_ATK1])
            goto stopattack; // Oh, gross hack!
        st = caststate->nextstate;
        caststate = &states[st];
        castframes++;

        // sound hacks....
        switch (st) {
        case S_PLAY_ATK1:
            sfx = sfx_dshtgn;
            break;
        case S_POSS_ATK2:
            sfx = sfx_pistol;
            break;
        case S_SPOS_ATK2:
            sfx = sfx_shotgn;
            break;
        case S_VILE_ATK2:
            sfx = sfx_vilatk;
            break;
        case S_SKEL_FIST2:
            sfx = sfx_skeswg;
            break;
        case S_SKEL_FIST4:
            sfx = sfx_skepch;
            break;
        case S_SKEL_MISS2:
            sfx = sfx_skeatk;
            break;
        case S_FATT_ATK8:
        case S_FATT_ATK5:
        case S_FATT_ATK2:
            sfx = sfx_firsht;
            break;
        case S_CPOS_ATK2:
        case S_CPOS_ATK3:
        case S_CPOS_ATK4:
            sfx = sfx_shotgn;
            break;
        case S_TROO_ATK3:
            sfx = sfx_claw;
            break;
        case S_SARG_ATK2:
            sfx = sfx_sgtatk;
            break;
        case S_BOSS_ATK2:
        case S_BOS2_ATK2:
        case S_HEAD_ATK2:
            sfx = sfx_firsht;
            break;
        case S_SKULL_ATK2:
            sfx = sfx_sklatk;
            break;
        case S_SPID_ATK2:
        case S_SPID_ATK3:
            sfx = sfx_shotgn;
            break;
        case S_BSPI_ATK2:
            sfx = sfx_plasma;
            break;
        case S_CYBER_ATK2:
        case S_CYBER_ATK4:
        case S_CYBER_ATK6:
            sfx = sfx_rlaunc;
            break;
        case S_PAIN_ATK3:
            sfx = sfx_sklatk;
            break;
        default:
            sfx = 0;
            break;
        }

        if (sfx)
            S_StartSound(nullptr, sfx);
    }

    if (castframes == 12) {
        // go into attack frame
        castattacking = true;
        if (castonmelee)
            caststate = &states[mobjinfo[castorder[castnum].type].meleestate];
        else
            caststate = &states[mobjinfo[castorder[castnum].type].missilestate];
        castonmelee ^= 1;
        if (caststate == &states[S_NULL]) {
            if (castonmelee)
                caststate = &states[mobjinfo[castorder[castnum].type].meleestate];
            else
                caststate = &states[mobjinfo[castorder[castnum].type].missilestate];
        }
    }

    if (castattacking) {
        if (castframes == 24 || caststate == &states[mobjinfo[castorder[castnum].type].seestate]) {
        stopattack:
            castattacking = false;
            castframes = 0;
            caststate = &states[mobjinfo[castorder[castnum].type].seestate];
        }
    }

    casttics = caststate->tics;
    if (casttics == -1)
        casttics = 15;
}


//
// F_CastResponder
//

static boolean F_CastResponder(event_t* ev)
{
    if (ev->type != ev_keydown)
        return false;

    if (castdeath)
        return true; // already in dying frames

    // go into death frame
    castdeath = true;
    caststate = &states[mobjinfo[castorder[castnum].type].deathstate];
    casttics = caststate->tics;
    castframes = 0;
    castattacking = false;
    if (mobjinfo[castorder[castnum].type].deathsound)
        S_StartSound(nullptr, mobjinfo[castorder[castnum].type].deathsound);

    return true;
}


static void F_CastPrint(const char* text)
{
    const char* ch;
    int c;
    int cx;
    int w;
    int width;

    // find width
    ch = text;
    width = 0;

    while (ch) {
        c = *ch++;
        if (!c)
            break;
        c = toupper(c) - HU_FONTSTART;
        if (c < 0 || c > HU_FONTSIZE) {
            width += 4;
            continue;
        }

        w = SHORT(HU_FontChar(c)->width);
        width += w;
    }

    // draw it
    cx = 160 - width / 2;
    ch = text;
    while (ch) {
        c = *ch++;
        if (!c)
            break;
        c = toupper(c) - HU_FONTSTART;
        if (c < 0 || c > HU_FONTSIZE) {
            cx += 4;
            continue;
        }

        w = SHORT(HU_FontChar(c)->width);
        V_DrawPatch(cx, 180, 0, HU_FontChar(c));
        cx += w;
    }
}


//
// F_CastDrawer
//
void V_DrawPatchFlipped(int x, int y, int scrn, patch_t* patch);

static void F_CastDrawer()
{
    spritedef_t* sprdef;
    spriteframe_t* sprframe;
    int lump;
    boolean flip;
    patch_t* patch;

    // erase the entire screen to a background
    V_DrawPatch(0, 0, 0, W_CacheLumpNameAs<patch_t>("BOSSBACK", PU_CACHE));

    F_CastPrint(DEH_String(castorder[castnum].name));

    // draw the current frame in the middle of the screen
    sprdef = &R_Data().sprites[caststate->sprite];
    sprframe = &sprdef->spriteframes[caststate->frame & FF_FRAMEMASK];
    if (sprframe->rotate < 0)
        return; // (a frame the WADs have no picture for)
    lump = sprframe->lump[0];
    flip = (boolean)sprframe->flip[0];

    patch = W_CacheLumpNumAs<patch_t>(lump + R_Data().firstspritelump, PU_CACHE);
    if (flip)
        V_DrawPatchFlipped(160, 170, 0, patch);
    else
        V_DrawPatch(160, 170, 0, patch);
}


//
// F_DrawPatchCol: a column of the picture at the frame's column x, its top
// the classic screen's (V_ClassicY).
//
static void F_DrawPatchCol(int x, patch_t* patch, int col)
{
    column_t* column;
    byte* source;
    byte* dest;
    byte* desttop;
    int count;

    column = patch->column(col);
    desttop = screens[0] + V_ClassicY(0) * SCREENPITCH + x;

    // step through the posts in a column
    while (!column->isEnd()) {
        source = column->pixels();
        dest = desttop + column->topdelta * SCREENPITCH;
        count = column->length;

        while (count--) {
            *dest = *source++;
            dest += SCREENPITCH;
        }
        column = column->next();
    }
}


//
// F_BunnyScroll
//
static void F_BunnyScroll()
{
    int scrolled;
    int x;
    patch_t* p1;
    patch_t* p2;
    char name[10];
    int stage;
    static int laststage;
    PER_GAME(laststage);

    p1 = W_CacheLumpNameAs<patch_t>("PFUB2", PU_LEVEL);
    p2 = W_CacheLumpNameAs<patch_t>("PFUB1", PU_LEVEL);

    V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT);

    scrolled = 320 - (finalecount - 230) / 2;
    if (scrolled > 320)
        scrolled = 320;
    if (scrolled < 0)
        scrolled = 0;

    // The 2024 re-release's pictures are widescreen: their classic 320
    // columns are the middle ones. A widescreen frame shows the classic
    // screen's columns and those either side (x from -WIDESCREENDELTA):
    // more of a wide picture, or black beside a classic one.
    auto middle = [](const patch_t* p) {
        const int width = SHORT(p->width);
        return width > 320 ? (width - 320) / 2 : 0;
    };
    const byte black = V_PatchRemap()[0];
    for (x = -WIDESCREENDELTA; x < V_ClassicRight(); x++) {
        patch_t* p = x + scrolled < 320 ? p1 : p2;
        const int col =
            x + scrolled < 320 ? x + scrolled + middle(p1) : x + scrolled - 320 + middle(p2);
        const int column = V_ClassicX(x);
        // (Black first: above and below the picture too, a frame taller
        // than the classic screen.)
        for (int y = 0; y < SCREENHEIGHT; ++y)
            screens[0][y * SCREENPITCH + column] = black;
        if (col >= 0 && col < SHORT(p->width))
            F_DrawPatchCol(column, p, col);
    }

    if (finalecount < 1130)
        return;
    if (finalecount < 1180) {
        V_DrawPatch((ORIGWIDTH - 13 * 8) / 2, (SCREENHEIGHT - 8 * 8) / 2, 0,
                    W_CacheLumpNameAs<patch_t>("END0", PU_CACHE));
        laststage = 0;
        return;
    }

    stage = (finalecount - 1180) / 5;
    if (stage > 6)
        stage = 6;
    if (stage > laststage) {
        S_StartSound(nullptr, sfx_pistol);
        laststage = stage;
    }

    snprintf(name, sizeof(name), "END%i", stage);
    V_DrawPatch((ORIGWIDTH - 13 * 8) / 2, (SCREENHEIGHT - 8 * 8) / 2, 0,
                W_CacheLumpNameAs<patch_t>(name, PU_CACHE));
}


//
// F_Drawer
//
void F_Drawer()
{
    if (finalestage == 2) {
        F_CastDrawer();
        return;
    }
    if (finalestage == 3) {
        const char* back = customFinale.background.c_str();
        V_DrawPatch(
            0, 0, 0,
            W_CacheLumpNameAs<patch_t>(W_CheckNumForName(back) >= 0 ? back : "BOSSBACK", PU_CACHE));
        const CustomCastMember& m = customFinale.cast[customMember];
        F_CastPrint(m.name.c_str());
        const CustomCastFrame& f = (customAlive ? m.alive : m.death)[customFrame];
        int lump = W_CheckNumForNameIn(f.lump.c_str(), kNsSprites);
        if (lump < 0)
            lump = W_CheckNumForName(f.lump.c_str());
        if (lump >= 0) {
            auto* patch = W_CacheLumpNumAs<patch_t>(lump, PU_CACHE);
            if (f.flipped)
                V_DrawPatchFlipped(160, 170, 0, patch);
            else
                V_DrawPatch(160, 170, 0, patch);
        }
        return;
    }

    if (!finalestage)
        F_TextWrite();
    else if (endArt == EndArt::Picture) {
        const char* pic = endPicture.c_str();
        V_DrawPatch(
            0, 0, 0,
            W_CacheLumpNameAs<patch_t>(W_CheckNumForName(pic) >= 0 ? pic : "CREDIT", PU_CACHE));
    } else if (endArt == EndArt::Bunny)
        F_BunnyScroll();
    else {
        switch (G_Session().gameepisode) {
        case 1:
            if (D_Game().gamemode == retail)
                V_DrawPatch(0, 0, 0, W_CacheLumpNameAs<patch_t>("CREDIT", PU_CACHE));
            else
                V_DrawPatch(0, 0, 0, W_CacheLumpNameAs<patch_t>("HELP2", PU_CACHE));
            break;
        case 2:
            V_DrawPatch(0, 0, 0, W_CacheLumpNameAs<patch_t>("VICTORY2", PU_CACHE));
            break;
        case 3:
            F_BunnyScroll();
            break;
        case 4:
            V_DrawPatch(0, 0, 0, W_CacheLumpNameAs<patch_t>("ENDPIC", PU_CACHE));
            break;
        default: // episodes past the original ones (UMAPINFO)
            V_DrawPatch(0, 0, 0, W_CacheLumpNameAs<patch_t>("CREDIT", PU_CACHE));
            break;
        }
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(customTics, customAlive, customFrame, customFinale, customMember, castframes, endPicture,
         finaleflat, finaleInfo, finaletext, castonmelee, finalecount, finalestage, finaleEnding,
         castattacking, endArt, castnum, casttics, castdeath, caststate);

} // namespace engine
