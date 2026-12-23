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
//	Status bar code.
//	Does the face/direction indicator animatin.
//	Does palette indicators as well (red pain/berserk, bright pickup)
//
//-----------------------------------------------------------------------------

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/deh_misc.h"
#include "core/per_game.h"
#include "sys/i_system.h"
#include "sys/i_video.h"
#include "core/z_zone.h"
#include "core/m_random.h"
#include "wad/w_wad.h"

#include "core/doomdef.h"

#include "game/g_game.h"
#include "game/g_mapinfo.h"

#include "ui/m_layout_rows.h"
#include "ui/st_stuff.h"
#include "ui/hud_layout.h"
#include "ui/st_sbardef.h"
#include "ui/st_lib.h"
#include "render/r_local.h"

#include "play/p_play.h"
#include "play/p_inter.h"

#include "ui/am_map.h"
#include "ui/hu_stuff.h"
#include "render/v_buttons.h"
#include "ui/m_menu.h"
#include "game/m_cheat.h"

#include "sound/s_sound.h"

// Needs access to LFB.
#include "render/v_video.h"

// State.
#include "core/doomstat.h"

// Data.
#include "core/dstrings.h"
#include "core/sounds.h"
#include "game/g_session.h"

namespace engine {


//
// STATUS BAR DATA
//


// Palette indices.
// For damage/bonus red-/gold-shifts
constexpr auto STARTREDPALS = 1;
constexpr auto STARTBONUSPALS = 9;
constexpr auto NUMREDPALS = 8;
constexpr auto NUMBONUSPALS = 4;
// Radiation suit, green shift.
constexpr auto RADIATIONPAL = 13;

// N/256*100% probability
//  that the normal face state will change

// For Responder

// Location of status bar
constexpr auto ST_X = 0;

constexpr auto ST_FX = 143;

// Number of status faces.
constexpr auto ST_NUMPAINFACES = 5;
constexpr auto ST_NUMSTRAIGHTFACES = 3;
constexpr auto ST_NUMTURNFACES = 2;
constexpr auto ST_NUMSPECIALFACES = 3;

constexpr auto ST_FACESTRIDE = (ST_NUMSTRAIGHTFACES + ST_NUMTURNFACES + ST_NUMSPECIALFACES);

constexpr auto ST_NUMEXTRAFACES = 2;

constexpr auto ST_NUMFACES = (ST_FACESTRIDE * ST_NUMPAINFACES + ST_NUMEXTRAFACES);

constexpr auto ST_TURNOFFSET = (ST_NUMSTRAIGHTFACES);
constexpr auto ST_OUCHOFFSET = (ST_TURNOFFSET + ST_NUMTURNFACES);
constexpr auto ST_EVILGRINOFFSET = (ST_OUCHOFFSET + 1);
constexpr auto ST_RAMPAGEOFFSET = (ST_EVILGRINOFFSET + 1);
constexpr auto ST_GODFACE = (ST_NUMPAINFACES * ST_FACESTRIDE);
constexpr auto ST_DEADFACE = (ST_GODFACE + 1);

constexpr auto ST_FACESX = 143;
constexpr auto ST_FACESY = 168;

constexpr auto ST_EVILGRINCOUNT = (2 * TICRATE);
constexpr auto ST_STRAIGHTFACECOUNT = (TICRATE / 2);
constexpr auto ST_TURNCOUNT = (1 * TICRATE);
constexpr auto ST_RAMPAGEDELAY = (2 * TICRATE);

constexpr auto ST_MUCHPAIN = 20;


// Location and size of statistics,
//  justified according to widget type.
// Problem is, within which space? STbar? Screen?
// Note: this could be read in by a lump.
//       Problem is, is the stuff rendered
//       into a buffer,
//       or into the frame buffer?

// AMMO number pos.
constexpr auto ST_AMMOWIDTH = 3;
constexpr auto ST_AMMOX = 44;
constexpr auto ST_AMMOY = 171;

// HEALTH number pos.
constexpr auto ST_HEALTHX = 90;
constexpr auto ST_HEALTHY = 171;

// Weapon pos.
constexpr auto ST_ARMSX = 111;
constexpr auto ST_ARMSY = 172;
constexpr auto ST_ARMSBGX = 104;
constexpr auto ST_ARMSBGY = 168;
constexpr auto ST_ARMSXSPACE = 12;
constexpr auto ST_ARMSYSPACE = 10;

// Frags pos.
constexpr auto ST_FRAGSX = 138;
constexpr auto ST_FRAGSY = 171;
constexpr auto ST_FRAGSWIDTH = 2;

// ARMOR number pos.
constexpr auto ST_ARMORX = 221;
constexpr auto ST_ARMORY = 171;

// Key icon positions.
constexpr auto ST_KEY0X = 239;
constexpr auto ST_KEY0Y = 171;
constexpr auto ST_KEY1X = 239;
constexpr auto ST_KEY1Y = 181;
constexpr auto ST_KEY2X = 239;
constexpr auto ST_KEY2Y = 191;

// Ammunition counter.
constexpr auto ST_AMMO0WIDTH = 3;
constexpr auto ST_AMMO0X = 288;
constexpr auto ST_AMMO0Y = 173;
constexpr auto ST_AMMO1WIDTH = ST_AMMO0WIDTH;
constexpr auto ST_AMMO1X = 288;
constexpr auto ST_AMMO1Y = 179;
constexpr auto ST_AMMO2WIDTH = ST_AMMO0WIDTH;
constexpr auto ST_AMMO2X = 288;
constexpr auto ST_AMMO2Y = 191;
constexpr auto ST_AMMO3WIDTH = ST_AMMO0WIDTH;
constexpr auto ST_AMMO3X = 288;
constexpr auto ST_AMMO3Y = 185;

// Indicate maximum ammunition.
// Only needed because backpack exists.
constexpr auto ST_MAXAMMO0WIDTH = 3;
constexpr auto ST_MAXAMMO0X = 314;
constexpr auto ST_MAXAMMO0Y = 173;
constexpr auto ST_MAXAMMO1WIDTH = ST_MAXAMMO0WIDTH;
constexpr auto ST_MAXAMMO1X = 314;
constexpr auto ST_MAXAMMO1Y = 179;
constexpr auto ST_MAXAMMO2WIDTH = ST_MAXAMMO0WIDTH;
constexpr auto ST_MAXAMMO2X = 314;
constexpr auto ST_MAXAMMO2Y = 191;
constexpr auto ST_MAXAMMO3WIDTH = ST_MAXAMMO0WIDTH;
constexpr auto ST_MAXAMMO3X = 314;
constexpr auto ST_MAXAMMO3Y = 185;

// pistol

// shotgun

// chain gun

// missile launcher

// plasma gun

// bfg

// WPNS title

// DETH title

//Incoming messages window location
//UNUSED
// #define ST_MSGTEXTX	   (viewwindowx)
// #define ST_MSGTEXTY	   (viewwindowy+viewheight-18)
// Dimensions given in characters.
constexpr auto ST_MSGWIDTH = 52;
// Or shall I say, in lines?


// Width, in characters again.
// Height, in lines.


// main player in game
static player_t* plyr;

// ST_Start() has just been called
static boolean st_firsttime;

// used to execute ST_Init() only once
static int veryfirsttime = 1;

// lump number for PLAYPAL
static int lu_palette;

// used for timing
static unsigned int st_clock;

// used for making messages go away
static int st_msgcounter = 0;

// used when in chat
static st_chatstateenum_t st_chatstate;

// whether in automap or first-person
static st_stateenum_t st_gamestate;

// whether left-side main status bar is active
static boolean st_statusbaron;

// whether status bar chat is active
static boolean st_chat;

// value of st_chat before message popped up
static boolean st_oldchat;

// whether chat window has the cursor on
static boolean st_cursoron;

// !deathmatch
static boolean st_notdeathmatch;

// !deathmatch && st_statusbaron
static boolean st_armson;

// !deathmatch
static boolean st_fragson;

// main bar left
static patch_t* sbar;

// 0-9, tall numbers
static patch_t* tallnum[10];

// tall % sign
static patch_t* tallpercent;

// 0-9, short, yellow (,different!) numbers
static patch_t* shortnum[10];

// 3 key-cards, 3 skulls
static patch_t* keys[NUMCARDS];

// face status patches
static patch_t* faces[ST_NUMFACES];

// face background
static patch_t* faceback;

// main bar right
static patch_t* armsbg;

// weapon ownership patches
static patch_t* arms[6][2];

// ready-weapon widget
static st_number_t w_ready;

// in deathmatch only, summary of frags stats
static st_number_t w_frags;

// health widget
static st_percent_t w_health;

// arms background
static st_binicon_t w_armsbg;


// weapon ownership widgets
static st_multicon_t w_arms[6];

// face status widget
static st_multicon_t w_faces;

// keycard widgets
static st_multicon_t w_keyboxes[3];

// armor widget
static st_percent_t w_armor;

// ammo widgets
static st_number_t w_ammo[4];

// max ammo widgets
static st_number_t w_maxammo[4];


// number of frags so far in deathmatch
static int st_fragscount;

// used to use appopriately pained face
static int st_oldhealth = -1;

// used for evil grin
static boolean oldweaponsowned[NUMWEAPONS];

// count until face changes
static int st_facecount = 0;

// current face index, used by w_faces
static int st_faceindex = 0;

// holds key-type for each key box on bar
static int keyboxes[3];

// a random number per tick
static int st_randomnumber;


// Massive bunches of cheat shit
//  to keep it from being easy to figure them out.
// Yeah, right...
static unsigned char cheat_mus_seq[] = {0xb2, 0x26, 0xb6, 0xae, 0xea, 1, 0, 0, 0xff};

static unsigned char cheat_choppers_seq[] = {
    0xb2, 0x26, 0xe2, 0x32, 0xf6, 0x2a, 0x2a, 0xa6, 0x6a, 0xea, 0xff // id...
};

static unsigned char cheat_god_seq[] = {
    0xb2, 0x26, 0x26, 0xaa, 0x26, 0xff // iddqd
};

static unsigned char cheat_ammo_seq[] = {
    0xb2, 0x26, 0xf2, 0x66, 0xa2, 0xff // idkfa
};

static unsigned char cheat_ammonokey_seq[] = {
    0xb2, 0x26, 0x66, 0xa2, 0xff // idfa
};


// Smashing Pumpkins Into Samml Piles Of Putried Debris.
static unsigned char cheat_noclip_seq[] = {0xb2, 0x26, 0xea, 0x2a, 0xb2, // idspispopd
                                           0xea, 0x2a, 0xf6, 0x2a, 0x26, 0xff};

//
static unsigned char cheat_commercial_noclip_seq[] = {
    0xb2, 0x26, 0xe2, 0x36, 0xb2, 0x2a, 0xff // idclip
};


static unsigned char cheat_powerup_seq[7][10] = {
    {0xb2, 0x26, 0x62, 0xa6, 0x32, 0xf6, 0x36, 0x26, 0x6e, 0xff}, // beholdv
    {0xb2, 0x26, 0x62, 0xa6, 0x32, 0xf6, 0x36, 0x26, 0xea, 0xff}, // beholds
    {0xb2, 0x26, 0x62, 0xa6, 0x32, 0xf6, 0x36, 0x26, 0xb2, 0xff}, // beholdi
    {0xb2, 0x26, 0x62, 0xa6, 0x32, 0xf6, 0x36, 0x26, 0x6a, 0xff}, // beholdr
    {0xb2, 0x26, 0x62, 0xa6, 0x32, 0xf6, 0x36, 0x26, 0xa2, 0xff}, // beholda
    {0xb2, 0x26, 0x62, 0xa6, 0x32, 0xf6, 0x36, 0x26, 0x36, 0xff}, // beholdl
    {0xb2, 0x26, 0x62, 0xa6, 0x32, 0xf6, 0x36, 0x26, 0xff}        // behold
};


static unsigned char cheat_clev_seq[] = {
    0xb2, 0x26, 0xe2, 0x36, 0xa6, 0x6e, 1, 0, 0, 0xff // idclev
};


// my position cheat
static unsigned char cheat_mypos_seq[] = {
    0xb2, 0x26, 0xb6, 0xba, 0x2a, 0xf6, 0xea, 0xff // idmypos
};


// Now what?
static cheatseq_t cheat_mus = {cheat_mus_seq, nullptr};
static cheatseq_t cheat_god = {cheat_god_seq, nullptr};
static cheatseq_t cheat_ammo = {cheat_ammo_seq, nullptr};
static cheatseq_t cheat_ammonokey = {cheat_ammonokey_seq, nullptr};
static cheatseq_t cheat_noclip = {cheat_noclip_seq, nullptr};
static cheatseq_t cheat_commercial_noclip = {cheat_commercial_noclip_seq, nullptr};

static cheatseq_t cheat_powerup[7] = {
    {cheat_powerup_seq[0], nullptr}, {cheat_powerup_seq[1], nullptr},
    {cheat_powerup_seq[2], nullptr}, {cheat_powerup_seq[3], nullptr},
    {cheat_powerup_seq[4], nullptr}, {cheat_powerup_seq[5], nullptr},
    {cheat_powerup_seq[6], nullptr}};

static cheatseq_t cheat_choppers = {cheat_choppers_seq, nullptr};
static cheatseq_t cheat_clev = {cheat_clev_seq, nullptr};
static cheatseq_t cheat_mypos = {cheat_mypos_seq, nullptr};


//


//
// STATUS BAR CODE
//
static void ST_Stop();

static void ST_refreshBackground()
{
    if (st_statusbaron) {
        // In widescreen, a classic bar has the border beside it (the 2024
        // re-release's is wide enough to fill the frame).
        if (WIDESCREENDELTA > 0 && SHORT(sbar->width) < SCREENWIDTH)
            R_TileBorderFlat(screens[ST_BG], ST_HEIGHT);
        V_DrawPatch(ST_X, 0, ST_BG, sbar);

        if (G_Session().netgame)
            V_DrawPatch(ST_FX, 0, ST_BG, faceback);

        // The whole frame's width (in the classic screen's coordinates).
        V_CopyRect(ST_X - WIDESCREENDELTA, 0, ST_BG, SCREENWIDTH, ST_HEIGHT, ST_X - WIDESCREENDELTA,
                   ST_Y, ST_FG);
    }
}


// Respond to keyboard input events,
//  intercept cheats.
boolean ST_Responder(event_t* ev)
{
    int i;

    // Filter automap on/off.
    if (ev->type == ev_keyup && ((ev->data1 & 0xffff0000) == AM_MSGHEADER)) {
        switch (ev->data1) {
        case AM_MSGENTERED:
            st_gamestate = AutomapState;
            st_firsttime = true;
            break;

        case AM_MSGEXITED:
            //	I_Printf ("AM exited\n");
            st_gamestate = FirstPersonState;
            break;
        }
    }

    // if a user keypress...
    else if (ev->type == ev_keydown) {
        if (!G_Session().netgame) {
            // b. - enabled for more debug fun.
            // if (gameskill != sk_nightmare) {

            // 'dqd' cheat for toggleable god mode
            if (cht_CheckCheat(&cheat_god, ev->data1)) {
                G_MarkCheated();
                plyr->cheats ^= CF_GODMODE;
                if (plyr->cheats & CF_GODMODE) {
                    if (plyr->mo)
                        plyr->mo->health = DEH_Misc().godModeHealth;

                    plyr->health = DEH_Misc().godModeHealth;
                    plyr->message = STSTR_DQDON;
                } else
                    plyr->message = STSTR_DQDOFF;
            }
            // 'fa' cheat for killer fucking arsenal
            else if (cht_CheckCheat(&cheat_ammonokey, ev->data1)) {
                G_MarkCheated();
                plyr->armorpoints = DEH_Misc().idfaArmor;
                plyr->armortype = DEH_Misc().idfaArmorClass;

                for (i = 0; i < NUMWEAPONS; i++)
                    plyr->weaponowned[i] = true;

                for (i = 0; i < NUMAMMO; i++)
                    plyr->ammo[i] = plyr->maxammo[i];

                plyr->message = STSTR_FAADDED;
            }
            // 'kfa' cheat for key full ammo
            else if (cht_CheckCheat(&cheat_ammo, ev->data1)) {
                G_MarkCheated();
                plyr->armorpoints = DEH_Misc().idkfaArmor;
                plyr->armortype = DEH_Misc().idkfaArmorClass;

                for (i = 0; i < NUMWEAPONS; i++)
                    plyr->weaponowned[i] = true;

                for (i = 0; i < NUMAMMO; i++)
                    plyr->ammo[i] = plyr->maxammo[i];

                for (i = 0; i < NUMCARDS; i++)
                    plyr->cards[i] = true;

                plyr->message = STSTR_KFAADDED;
            }
            // 'mus' cheat for changing music
            else if (cht_CheckCheat(&cheat_mus, ev->data1)) {
                char buf[3];
                int musnum;

                plyr->message = STSTR_MUS;
                cht_GetParam(&cheat_mus, buf);

                if (D_Game().gamemode == commercial) {
                    musnum = mus_runnin + (buf[0] - '0') * 10 + buf[1] - '0' - 1;

                    if (((buf[0] - '0') * 10 + buf[1] - '0') > 35)
                        plyr->message = STSTR_NOMUS;
                    else
                        S_ChangeMusic(musnum, 1);
                } else {
                    musnum = mus_e1m1 + (buf[0] - '1') * 9 + (buf[1] - '1');

                    if (((buf[0] - '1') * 9 + buf[1] - '1') > 31)
                        plyr->message = STSTR_NOMUS;
                    else
                        S_ChangeMusic(musnum, 1);
                }
            }
            // Simplified, accepting both "noclip" and "idspispopd".
            // no clipping mode cheat
            else if (cht_CheckCheat(&cheat_noclip, ev->data1) ||
                     cht_CheckCheat(&cheat_commercial_noclip, ev->data1)) {
                G_MarkCheated();
                plyr->cheats ^= CF_NOCLIP;

                if (plyr->cheats & CF_NOCLIP)
                    plyr->message = STSTR_NCON;
                else
                    plyr->message = STSTR_NCOFF;
            }
            // 'behold?' power-up cheats
            for (i = 0; i < 6; i++) {
                if (cht_CheckCheat(&cheat_powerup[i], ev->data1)) {
                    G_MarkCheated();
                    if (!plyr->powers[i])
                        P_GivePower(plyr, i);
                    else if (i != pw_strength)
                        plyr->powers[i] = 1;
                    else
                        plyr->powers[i] = 0;

                    plyr->message = STSTR_BEHOLDX;
                }
            }

            // 'behold' power-up menu
            if (cht_CheckCheat(&cheat_powerup[6], ev->data1)) {
                plyr->message = STSTR_BEHOLD;
            }
            // 'choppers' invulnerability & chainsaw
            else if (cht_CheckCheat(&cheat_choppers, ev->data1)) {
                G_MarkCheated();
                plyr->weaponowned[wp_chainsaw] = true;
                plyr->powers[pw_invulnerability] = true;
                plyr->message = STSTR_CHOPPERS;
            }
            // 'mypos' for player position
            else if (cht_CheckCheat(&cheat_mypos, ev->data1)) {
                static char buf[ST_MSGWIDTH];
                PER_GAME(buf);
                snprintf(buf, sizeof(buf), "ang=0x%x;x,y=(0x%x,0x%x)",
                         players[G_Session().consoleplayer].mo->angle,
                         players[G_Session().consoleplayer].mo->x,
                         players[G_Session().consoleplayer].mo->y);
                plyr->message = buf;
            }
        }

        // 'clev' change-level cheat (not in a network game: as Chocolate
        // Doom's, the others would go on without it)
        if (!G_Session().netgame && cht_CheckCheat(&cheat_clev, ev->data1)) {
            char buf[3];
            int epsd;
            int map;

            cht_GetParam(&cheat_clev, buf);

            if (D_Game().gamemode == commercial) {
                epsd = 0;
                map = (buf[0] - '0') * 10 + buf[1] - '0';
            } else {
                epsd = buf[0] - '0';
                map = buf[1] - '0';
            }

            // Catch invalid maps. (Doom II's episode is 0: once refused as
            // less than 1, IDCLEV did nothing there. As Chocolate Doom:
            // MAP01 to MAP40.)
            if (map < 1)
                return false;
            if (D_Game().gamemode == commercial) {
                if (map > 40)
                    return false;
            } else {
                if (epsd < 1)
                    return false;
                // Ohmygod - this is not going to work.
                if ((D_Game().gamemode == retail) && ((epsd > 4) || (map > 9)))
                    return false;
                if ((D_Game().gamemode == registered) && ((epsd > 3) || (map > 9)))
                    return false;
                if ((D_Game().gamemode == shareware) && ((epsd > 1) || (map > 9)))
                    return false;
            }
            // (A map the game does not have: refused, not an error.)
            if (W_CheckNumForName(
                    G_MapName(D_Game().gamemode == commercial ? 1 : epsd, map).c_str()) < 0)
                return false;

            // So be it.
            plyr->message = STSTR_CLEV;
            G_DeferedInitNew(G_Session().gameskill, epsd, map);
            G_NextGameNotCounted(); // (a level chosen)
        }
    }
    return false;
}


static int ST_calcPainOffset()
{
    int health;
    static int lastcalc;
    static int oldhealth = -1;
    PER_GAME(lastcalc, oldhealth);

    health = plyr->health > 100 ? 100 : plyr->health;

    if (health != oldhealth) {
        lastcalc = ST_FACESTRIDE * (((100 - health) * ST_NUMPAINFACES) / 101);
        oldhealth = health;
    }
    return lastcalc;
}


//
// This is a not-very-pretty routine which handles
//  the face states and their timing.
// the precedence of expressions is:
//  dead > evil grin > turned head > straight ahead
//
static void ST_updateFaceWidget()
{
    int i;
    angle_t badguyangle;
    angle_t diffang;
    static int lastattackdown = -1;
    static int priority = 0;
    PER_GAME(lastattackdown, priority);
    boolean doevilgrin;

    if (priority < 10) {
        // dead
        if (!plyr->health) {
            priority = 9;
            st_faceindex = ST_DEADFACE;
            st_facecount = 1;
        }
    }

    if (priority < 9) {
        if (plyr->bonuscount) {
            // picking up bonus
            doevilgrin = false;

            for (i = 0; i < NUMWEAPONS; i++) {
                if (oldweaponsowned[i] != plyr->weaponowned[i]) {
                    doevilgrin = true;
                    oldweaponsowned[i] = plyr->weaponowned[i];
                }
            }
            if (doevilgrin) {
                // evil grin if just picked up weapon
                priority = 8;
                st_facecount = ST_EVILGRINCOUNT;
                st_faceindex = ST_calcPainOffset() + ST_EVILGRINOFFSET;
            }
        }
    }

    if (priority < 8) {
        if (plyr->damagecount && plyr->attacker && plyr->attacker != plyr->mo) {
            // being attacked
            priority = 7;

            if (plyr->health - st_oldhealth > ST_MUCHPAIN) {
                st_facecount = ST_TURNCOUNT;
                st_faceindex = ST_calcPainOffset() + ST_OUCHOFFSET;
            } else {
                badguyangle =
                    R_PointToAngle2(plyr->mo->x, plyr->mo->y, plyr->attacker->x, plyr->attacker->y);

                if (badguyangle > plyr->mo->angle) {
                    // whether right or left
                    diffang = badguyangle - plyr->mo->angle;
                    i = diffang > ANG180;
                } else {
                    // whether left or right
                    diffang = plyr->mo->angle - badguyangle;
                    i = diffang <= ANG180;
                } // confusing, aint it?


                st_facecount = ST_TURNCOUNT;
                st_faceindex = ST_calcPainOffset();

                if (diffang < ANG45) {
                    // head-on
                    st_faceindex += ST_RAMPAGEOFFSET;
                } else if (i) {
                    // turn face right
                    st_faceindex += ST_TURNOFFSET;
                } else {
                    // turn face left
                    st_faceindex += ST_TURNOFFSET + 1;
                }
            }
        }
    }

    if (priority < 7) {
        // getting hurt because of your own damn stupidity
        if (plyr->damagecount) {
            if (plyr->health - st_oldhealth > ST_MUCHPAIN) {
                priority = 7;
                st_facecount = ST_TURNCOUNT;
                st_faceindex = ST_calcPainOffset() + ST_OUCHOFFSET;
            } else {
                priority = 6;
                st_facecount = ST_TURNCOUNT;
                st_faceindex = ST_calcPainOffset() + ST_RAMPAGEOFFSET;
            }
        }
    }

    if (priority < 6) {
        // rapid firing
        if (plyr->attackdown) {
            if (lastattackdown == -1)
                lastattackdown = ST_RAMPAGEDELAY;
            else if (!--lastattackdown) {
                priority = 5;
                st_faceindex = ST_calcPainOffset() + ST_RAMPAGEOFFSET;
                st_facecount = 1;
                lastattackdown = 1;
            }
        } else
            lastattackdown = -1;
    }

    if (priority < 5) {
        // invulnerability
        if ((plyr->cheats & CF_GODMODE) || plyr->powers[pw_invulnerability]) {
            priority = 4;

            st_faceindex = ST_GODFACE;
            st_facecount = 1;
        }
    }

    // look left or look right if the facecount has timed out
    if (!st_facecount) {
        st_faceindex = ST_calcPainOffset() + (st_randomnumber % 3);
        st_facecount = ST_STRAIGHTFACECOUNT;
        priority = 0;
    }

    st_facecount--;
}

// Owned weapons 2-7 as ints for the arms icons (the multicon widget reads
// an int; player_t::weaponowned is bool).
static int st_armsowned[6];

static void ST_updateArmsOwned()
{
    for (int i = 0; i < 6; i++)
        st_armsowned[i] = plyr->weaponowned[i + 1] ? 1 : 0;
}

static void ST_updateWidgets()
{
    static int largeammo = 1994; // means "n/a"
    PER_GAME(largeammo);
    int i;

    ST_updateArmsOwned();

    // must redirect the pointer if the ready weapon has changed.
    //  if (w_ready.data != plyr->readyweapon)
    //  {
    if (weaponinfo[plyr->readyweapon].ammo == am_noammo)
        w_ready.num = &largeammo;
    else
        w_ready.num = &plyr->ammo[weaponinfo[plyr->readyweapon].ammo];
    //{
    // static int tic=0;
    // static int dir=-1;
    // if (!(tic&15))
    //   plyr->ammo[weaponinfo[plyr->readyweapon].ammo]+=dir;
    // if (plyr->ammo[weaponinfo[plyr->readyweapon].ammo] == -100)
    //   dir = 1;
    // tic++;
    // }
    w_ready.data = plyr->readyweapon;

    // if (*w_ready.on)
    //  STlib_updateNum(&w_ready, true);
    // refresh weapon change
    //  }

    // update keycard multiple widgets
    for (i = 0; i < 3; i++) {
        keyboxes[i] = plyr->cards[i] ? i : -1;

        if (plyr->cards[i + 3])
            keyboxes[i] = i + 3;
    }

    // refresh everything if this is him coming back to life
    ST_updateFaceWidget();

    // used by the w_armsbg widget
    st_notdeathmatch = !G_Session().deathmatch;

    // used by w_arms[] widgets
    st_armson = st_statusbaron && !G_Session().deathmatch;

    // used by w_frags widget
    st_fragson = G_Session().deathmatch && st_statusbaron;
    st_fragscount = 0;

    for (i = 0; i < MAXPLAYERS; i++) {
        if (i != G_Session().consoleplayer)
            st_fragscount += plyr->frags[i];
        else
            st_fragscount -= plyr->frags[i];
    }

    // get rid of chat window if up because of message
    if (!--st_msgcounter)
        st_chat = st_oldchat;
}

void ST_Ticker()
{
    st_clock++;
    st_randomnumber = M_Random();
    ST_updateWidgets();
    st_oldhealth = plyr->health;
    SB_Ticker();
}

static int st_palette = 0;

static void ST_doPaletteStuff()
{
    int palette;
    byte* pal;
    int cnt;
    int bzc;

    cnt = plyr->damagecount;

    if (plyr->powers[pw_strength]) {
        // slowly fade the berzerk out
        bzc = 12 - (plyr->powers[pw_strength] >> 6);

        if (bzc > cnt)
            cnt = bzc;
    }

    if (cnt) {
        palette = (cnt + 7) >> 3;

        if (palette >= NUMREDPALS)
            palette = NUMREDPALS - 1;

        palette += STARTREDPALS;
    }

    else if (plyr->bonuscount) {
        palette = (plyr->bonuscount + 7) >> 3;

        if (palette >= NUMBONUSPALS)
            palette = NUMBONUSPALS - 1;

        palette += STARTBONUSPALS;
    }

    else if (plyr->powers[pw_ironfeet] > 4 * 32 || plyr->powers[pw_ironfeet] & 8)
        palette = RADIATIONPAL;
    else
        palette = 0;

    if (palette != st_palette) {
        st_palette = palette;
        pal = W_CacheLumpNumAs<byte>(lu_palette, PU_CACHE) + palette * 768;
        I_SetPalette(pal);
    }
}

static void ST_drawWidgets(boolean refresh)
{
    int i;

    // used by w_arms[] widgets
    st_armson = st_statusbaron && !G_Session().deathmatch;

    // used by w_frags widget
    st_fragson = G_Session().deathmatch && st_statusbaron;

    STlib_updateNum(&w_ready, refresh);

    for (i = 0; i < 4; i++) {
        STlib_updateNum(&w_ammo[i], refresh);
        STlib_updateNum(&w_maxammo[i], refresh);
    }

    STlib_updatePercent(&w_health, refresh);
    STlib_updatePercent(&w_armor, refresh);

    STlib_updateBinIcon(&w_armsbg, refresh);

    for (i = 0; i < 6; i++)
        STlib_updateMultIcon(&w_arms[i], refresh);

    STlib_updateMultIcon(&w_faces, refresh);

    for (i = 0; i < 3; i++)
        STlib_updateMultIcon(&w_keyboxes[i], refresh);

    STlib_updateNum(&w_frags, refresh);
}

static void ST_doRefresh()
{
    st_firsttime = false;

    // draw status bar background to off-screen buff
    ST_refreshBackground();

    // and refresh all widgets
    ST_drawWidgets(true);
}

static void ST_diffDraw()
{
    // update all widgets
    ST_drawWidgets(false);
}

int ST_DisplayKey()
{
    return st_faceindex;
}

patch_t* ST_FacePatch()
{
    return faces[st_faceindex];
}

patch_t* ST_FaceBackPatch()
{
    return faceback;
}

void ST_Drawer(boolean fullscreen, boolean refresh)
{
    st_statusbaron = (!fullscreen) || AM_Active();
    st_firsttime = st_firsttime || refresh;

    // Do red-/gold-shifts from damage/items
    ST_doPaletteStuff();

    // A WAD's own status bar (SBARDEF) is drawn whole each frame.
    if (st_statusbaron && SB_DrawStatusBar(plyr))
        return;

    // (At the frame's bottom, in NATIVE's taller one.)
    const V_RowsAt bottom(V_Rows::Bottom);
    // If just after ST_Start(), refresh all
    if (st_firsttime)
        ST_doRefresh();
    // Otherwise, update as little as possible
    else
        ST_diffDraw();
}

//
// Full-screen HUD
//
// HUD: CORNERS and ONE LINE have no status bar. Its data over the view
// instead, in the status bar's digits, with the items' own sprites as icons,
// clear of the weapon in the middle.
//
namespace {

constexpr int kHudMargin = 3;

// The screen it is laid out on: the frame's (ui/hud_layout), at SIZE
// (hud_size) the larger the smaller it is drawn.
int hudWidth()
{
    return HUD_Places().width * 100 / M_HudSize();
}
int hudHeight()
{
    return HUD_Places().height * 100 / M_HudSize();
}

// Draws `patch` with its top-left corner at (left, top) of it.
void drawPatchAt(int left, int top, patch_t* patch)
{
    V_DrawPatchPercent(left, top, patch, M_HudSize());
}

// The status bar's small digits: at their own size in a smaller HUD too, or
// they could not be read.
int smallPercent()
{
    return std::max(100, M_HudSize());
}
// The width of one there.
int smallWidth()
{
    return (SHORT(shortnum[0]->width) * smallPercent() + M_HudSize() - 1) / M_HudSize();
}
// `patch`, one of them, with its bottom right corner at (right, bottom).
void drawSmallAt(int right, int bottom, patch_t* patch)
{
    const int percent = smallPercent();
    V_DrawPatchPercent(right * M_HudSize() / percent - SHORT(patch->width),
                       bottom * M_HudSize() / percent - SHORT(patch->height), patch, percent);
}

patch_t* hudIcon(const char* lump)
{
    const int num = W_CheckNumForName(lump);
    return num >= 0 ? W_CacheLumpNumAs<patch_t>(num, PU_CACHE) : nullptr;
}

// Right-aligned number in the large digits, ending at x; or in the small.
// Returns its left edge.
int drawHudNumber(int right, int bottom, int value, bool small)
{
    value = std::clamp(value, 0, 999);
    int x = right;
    do {
        if (small) {
            drawSmallAt(x, bottom, shortnum[value % 10]);
            x -= smallWidth();
        } else {
            patch_t* digit = tallnum[value % 10];
            x -= SHORT(digit->width);
            drawPatchAt(x, bottom - SHORT(digit->height), digit);
        }
        value /= 10;
    } while (value);
    return x;
}

// An icon in the middle of its column (`width` from x, `height` up), and the
// number right of it, as a percentage.
void drawHudPercent(int x, int bottom, const char* icon, int value)
{
    constexpr int kIconWidth = 32, kIconHeight = 18;
    if (patch_t* p = hudIcon(icon))
        drawPatchAt(x + (kIconWidth - SHORT(p->width)) / 2,
                    bottom - kIconHeight + (kIconHeight - SHORT(p->height)) / 2, p);
    const int right = x + kIconWidth + 4 + 3 * SHORT(tallnum[0]->width);
    const int base = bottom - (kIconHeight - SHORT(tallnum[0]->height)) / 2;
    drawHudNumber(right, base, value, false);
    drawPatchAt(right, base - SHORT(tallpercent->height), tallpercent);
}

// At the right end, from the right: how much ammo fits, small; the weapon's
// ammo; its icon, close by however many digits that has. Returns where they
// begin.
int drawHudAmmo(int right, int bottom)
{
    constexpr int kIconGap = 5;
    const ammotype_t ammo = weaponinfo[plyr->readyweapon].ammo;
    const int ammoRight = right - 3 * smallWidth() - 2;
    if (ammo == am_noammo) // (The fist, the chainsaw: the count's place left free.)
        return ammoRight - 3 * SHORT(tallnum[0]->width);
    static const char* const icons[NUMAMMO] = {"CLIPA0", "SHELA0", "CELLA0", "ROCKA0"};
    drawHudNumber(right, bottom, plyr->maxammo[ammo], true);
    int x = drawHudNumber(ammoRight, bottom, plyr->ammo[ammo], false);
    if (patch_t* p = hudIcon(icons[ammo])) {
        x -= kIconGap + SHORT(p->width);
        drawPatchAt(x, bottom - SHORT(p->height), p);
    }
    return x;
}

// The weapons, 2 to 7, those owned yellow, as on the status bar.
void drawHudArms(int right, int bottom)
{
    constexpr int kStep = 8;
    for (int i = 0; i < 6; ++i)
        drawSmallAt(right - (5 - i) * kStep, bottom, arms[i][plyr->weaponowned[i + 1]]);
}

// In deathmatch: in the HUD's letters, from the last.
void drawHudFrags(int right, int bottom)
{
    if (!G_Session().deathmatch)
        return;
    const std::string frags = "FRAGS " + std::to_string(st_fragscount);
    int x = right;
    for (auto c = frags.rbegin(); c != frags.rend(); ++c) {
        patch_t* const letter = *c == ' ' ? nullptr : HU_FontChar(*c - HU_FONTSTART);
        x -= letter ? SHORT(letter->width) : 4;
        if (letter)
            drawPatchAt(x, bottom - SHORT(letter->height), letter);
    }
}

// The keys, stacked; a skull key replaces the card of the same colour.
void drawHudKeys(int right, int bottom)
{
    for (int i = 0; i < 3; ++i) {
        int key = -1;
        if (plyr->cards[i])
            key = i;
        if (plyr->cards[i + 3])
            key = i + 3;
        if (key < 0)
            continue;
        patch_t* p = keys[key];
        const int h = SHORT(p->height) + 1;
        drawPatchAt(right - SHORT(p->width), bottom - (3 - i) * h, p);
    }
}

const char* armorIcon()
{
    return plyr->armortype >= 2 ? "ARM2A0" : "ARM1A0";
}

constexpr int kHudRow = 20; // from a row to the one above

// The bottom right corner: the ammo, the keys beside it, the weapons above it.
void drawHudRight(int bottom)
{
    const int right = hudWidth() - kHudMargin;
    const int left = drawHudAmmo(right, bottom);
    drawHudArms(right, bottom - kHudRow);
    drawHudFrags(right, bottom - kHudRow - 13);
    drawHudKeys(left - 4, bottom);
}

// FACE: the status bar's, at the bottom in the middle.
// The face's size on the status bar, where it sits a little left of the
// middle (its offsets as there: it looks round).
constexpr int kFaceWidth = 24, kFaceHeight = 31;

void drawHudFace()
{
    constexpr int kWidth = kFaceWidth, kHeight = kFaceHeight, kInset = 5;
    patch_t* const face = ST_FacePatch();
    drawPatchAt((hudWidth() - kWidth) / 2 - kInset - SHORT(face->leftoffset),
                hudHeight() - kHeight - 1 - SHORT(face->topoffset), face);
}

// HUD: CORNERS. Health at the bottom left, armor above it.
void drawHudCorners()
{
    const int bottom = hudHeight() - kHudMargin;
    drawHudPercent(kHudMargin, bottom, "MEDIA0", plyr->health);
    if (plyr->armorpoints > 0)
        drawHudPercent(kHudMargin, bottom - kHudRow, armorIcon(), plyr->armorpoints);
    drawHudRight(bottom);
}

// An icon, smaller than it is (the line has to end before the face), beside
// the middle of the number right of it: returns where that ends.
int drawHudItem(int x, int bottom, const char* icon, int value)
{
    constexpr int kIconPercent = 60;
    if (patch_t* p = hudIcon(icon)) {
        const int middle = bottom - SHORT(tallnum[0]->height) / 2;
        V_DrawPatchPercent(x * 100 / kIconPercent,
                           middle * 100 / kIconPercent - SHORT(p->height) / 2, p,
                           M_HudSize() * kIconPercent / 100);
        x += SHORT(p->width) * kIconPercent / 100 + 2;
    }
    const int right = x + 3 * SHORT(tallnum[0]->width);
    drawHudNumber(right, bottom, value, false);
    return right;
}

// HUD: ONE LINE. Health and armor at the left, and the corner.
void drawHudLine()
{
    const int bottom = hudHeight() - kHudMargin;
    const int x = drawHudItem(kHudMargin, bottom, "MEDIA0", plyr->health);
    if (plyr->armorpoints > 0)
        drawHudItem(x + 5, bottom, armorIcon(), plyr->armorpoints);
    drawHudRight(bottom);
}

} // namespace

int ST_FullscreenHudRows()
{
    // (In the HUD's own rows, from its bottom margin: then at its SIZE.)
    const int numbers = tallnum[0] ? SHORT(tallnum[0]->height) : 16;
    const int rows = (M_Settings().hud_face ? kFaceHeight + 1 : std::max(numbers, 18)) + kHudMargin;
    return (rows * M_HudSize() + 99) / 100;
}

void ST_DrawFullscreenHud()
{
    // What the HUD setting chose (ui/hud_layout): THE WAD'S its own; NONE
    // only the weapon, as Doom's largest view (the automap shows the status
    // bar, ST_Drawer).
    if (!plyr || !tallnum[0])
        return;
    switch (HUD_Kind()) {
    case HudKind::Wads:
        SB_DrawFullscreen(plyr);
        return;
    case HudKind::Corners:
    case HudKind::Line:
        break;
    default:
        return;
    }
    if (M_Settings().hud_face)
        drawHudFace();
    if (HUD_Kind() == HudKind::Line)
        drawHudLine();
    else
        drawHudCorners();
}

//
// WEAPON SELECT (HOLD), held: the weapon chosen with those before and after
// it (dimmed), as their pickups look, its name under them; the buttons
// that choose beside.
//
void ST_DrawWeaponChoice()
{
    int chosen = 0, before = 0, after = 0;
    if (!G_WeaponChoice(chosen, before, after))
        return;
    static const char* const kSprites[NUMWEAPONS] = {
        "", "PISTA0", "SHOTA0", "MGUNA0", "LAUNA0", "PLASA0", "BFUGA0", "CSAWA0", "SGN2A0"};
    static const char* const kNames[NUMWEAPONS] = {"FIST",     "PISTOL",          "SHOTGUN",
                                                   "CHAINGUN", "ROCKET LAUNCHER", "PLASMA GUN",
                                                   "BFG 9000", "CHAINSAW",        "SUPER SHOTGUN"};
    // In the classic screen's coordinates, its bottom kGap rows above what
    // is at the frame's bottom (the status bar, the HUD: ui/hud_layout).
    constexpr int kBottom = 150, kStep = 72, kNameY = kBottom + 4, kGap = 18;
    const V_RowsAt rows(HUD_Places().dataTop - kGap - kBottom);
    const byte* const remap = V_PatchRemap();
    byte dimmed[256];
    for (int i = 0; i < 256; ++i)
        dimmed[i] = remap[R_Data().colormaps[16 * 256 + i]];
    const auto draw = [&](int weapon, int middle, bool dim) {
        if (weapon < 0 || weapon >= NUMWEAPONS)
            return;
        const char* const name = kSprites[weapon];
        patch_t* const p = name[0] ? hudIcon(name) : nullptr;
        if (!p) { // (the fist: none; its name)
            const int width = M_StringWidth(kNames[weapon]);
            if (!dim)
                return;
            M_WriteText(middle - width / 2, kBottom - 8, kNames[weapon]);
            return;
        }
        if (dim)
            V_SetPatchRemap(dimmed);
        V_DrawPatch(middle - SHORT(p->width) / 2 + SHORT(p->leftoffset),
                    kBottom - SHORT(p->height) + SHORT(p->topoffset), 0, p);
        V_SetPatchRemap(remap);
    };
    constexpr int kMiddle = ORIGWIDTH / 2;
    if (before != wp_nochange && before != chosen)
        draw(before, kMiddle - kStep, true);
    if (after != wp_nochange && after != chosen && after != before)
        draw(after, kMiddle + kStep, true);
    draw(chosen, kMiddle, false);
    const std::string name = kNames[chosen];
    M_WriteText(kMiddle - M_StringWidth(name.c_str()) / 2, kNameY, name.c_str());
    // The buttons that choose (KEY BINDINGS' PREVIOUS and NEXT: L and R
    // unless changed).
    const std::string left(1, V_ButtonChar(V_PadButtonGlyph(M_Settings().weapon_select_prev)));
    const std::string right(1, V_ButtonChar(V_PadButtonGlyph(M_Settings().weapon_select_next)));
    M_WriteText(kMiddle - kStep - 40, kNameY, left.c_str());
    M_WriteText(kMiddle + kStep + 40 - M_StringWidth(right.c_str()), kNameY, right.c_str());
}

static void ST_loadGraphics()
{
    int i;
    int j;
    int facenum;

    char namebuf[9];

    // Load the numbers, tall and short
    for (i = 0; i < 10; i++) {
        snprintf(namebuf, sizeof(namebuf), "STTNUM%d", i);
        tallnum[i] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);

        snprintf(namebuf, sizeof(namebuf), "STYSNUM%d", i);
        shortnum[i] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
    }

    // Load percent key.
    //Note: why not load STMINUS here, too?
    tallpercent = W_CacheLumpNameAs<patch_t>("STTPRCNT", PU_STATIC);

    // key cards
    for (i = 0; i < NUMCARDS; i++) {
        snprintf(namebuf, sizeof(namebuf), "STKEYS%d", i);
        keys[i] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
    }

    // arms background
    armsbg = W_CacheLumpNameAs<patch_t>("STARMS", PU_STATIC);

    // arms ownership widgets
    for (i = 0; i < 6; i++) {
        snprintf(namebuf, sizeof(namebuf), "STGNUM%d", i + 2);

        // gray #
        arms[i][0] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);

        // yellow #
        arms[i][1] = shortnum[i + 2];
    }

    // face backgrounds for different color players
    snprintf(namebuf, sizeof(namebuf), "STFB%d", G_Session().consoleplayer);
    faceback = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);

    // status bar background bits
    sbar = W_CacheLumpNameAs<patch_t>("STBAR", PU_STATIC);

    // face states
    facenum = 0;
    for (i = 0; i < ST_NUMPAINFACES; i++) {
        for (j = 0; j < ST_NUMSTRAIGHTFACES; j++) {
            snprintf(namebuf, sizeof(namebuf), "STFST%d%d", i, j);
            faces[facenum++] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
        }
        snprintf(namebuf, sizeof(namebuf), "STFTR%d0", i); // turn right
        faces[facenum++] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
        snprintf(namebuf, sizeof(namebuf), "STFTL%d0", i); // turn left
        faces[facenum++] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
        snprintf(namebuf, sizeof(namebuf), "STFOUCH%d", i); // ouch!
        faces[facenum++] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
        snprintf(namebuf, sizeof(namebuf), "STFEVL%d", i); // evil grin ;)
        faces[facenum++] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
        snprintf(namebuf, sizeof(namebuf), "STFKILL%d", i); // pissed off
        faces[facenum++] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
    }
    faces[facenum++] = W_CacheLumpNameAs<patch_t>("STFGOD0", PU_STATIC);
    faces[facenum++] = W_CacheLumpNameAs<patch_t>("STFDEAD0", PU_STATIC);
}

static void ST_loadData()
{
    lu_palette = W_GetNumForName("PLAYPAL");
    ST_loadGraphics();
}

static void ST_initData()
{
    int i;

    st_firsttime = true;
    plyr = &players[G_Session().consoleplayer];

    st_clock = 0;
    st_chatstate = StartChatState;
    st_gamestate = FirstPersonState;

    st_statusbaron = true;
    st_oldchat = st_chat = false;
    st_cursoron = false;

    st_faceindex = 0;
    st_palette = -1;

    st_oldhealth = -1;

    for (i = 0; i < NUMWEAPONS; i++)
        oldweaponsowned[i] = plyr->weaponowned[i];

    for (i = 0; i < 3; i++)
        keyboxes[i] = -1;

    STlib_init();
}


static void ST_createWidgets()
{
    int i;

    // ready weapon ammo
    STlib_initNum(&w_ready, ST_AMMOX, ST_AMMOY, tallnum,
                  &plyr->ammo[weaponinfo[plyr->readyweapon].ammo], &st_statusbaron, ST_AMMOWIDTH);

    // the last weapon type
    w_ready.data = plyr->readyweapon;

    // health percentage
    STlib_initPercent(&w_health, ST_HEALTHX, ST_HEALTHY, tallnum, &plyr->health, &st_statusbaron,
                      tallpercent);

    // arms background
    STlib_initBinIcon(&w_armsbg, ST_ARMSBGX, ST_ARMSBGY, armsbg, &st_notdeathmatch,
                      &st_statusbaron);

    // weapons owned
    ST_updateArmsOwned();
    for (i = 0; i < 6; i++) {
        STlib_initMultIcon(&w_arms[i], ST_ARMSX + (i % 3) * ST_ARMSXSPACE,
                           ST_ARMSY + (i / 3) * ST_ARMSYSPACE, arms[i], &st_armsowned[i],
                           &st_armson);
    }

    // frags sum
    STlib_initNum(&w_frags, ST_FRAGSX, ST_FRAGSY, tallnum, &st_fragscount, &st_fragson,
                  ST_FRAGSWIDTH);

    // faces
    STlib_initMultIcon(&w_faces, ST_FACESX, ST_FACESY, faces, &st_faceindex, &st_statusbaron);

    // armor percentage - should be colored later
    STlib_initPercent(&w_armor, ST_ARMORX, ST_ARMORY, tallnum, &plyr->armorpoints, &st_statusbaron,
                      tallpercent);

    // keyboxes 0-2
    STlib_initMultIcon(&w_keyboxes[0], ST_KEY0X, ST_KEY0Y, keys, &keyboxes[0], &st_statusbaron);

    STlib_initMultIcon(&w_keyboxes[1], ST_KEY1X, ST_KEY1Y, keys, &keyboxes[1], &st_statusbaron);

    STlib_initMultIcon(&w_keyboxes[2], ST_KEY2X, ST_KEY2Y, keys, &keyboxes[2], &st_statusbaron);

    // ammo count (all four kinds)
    STlib_initNum(&w_ammo[0], ST_AMMO0X, ST_AMMO0Y, shortnum, &plyr->ammo[0], &st_statusbaron,
                  ST_AMMO0WIDTH);

    STlib_initNum(&w_ammo[1], ST_AMMO1X, ST_AMMO1Y, shortnum, &plyr->ammo[1], &st_statusbaron,
                  ST_AMMO1WIDTH);

    STlib_initNum(&w_ammo[2], ST_AMMO2X, ST_AMMO2Y, shortnum, &plyr->ammo[2], &st_statusbaron,
                  ST_AMMO2WIDTH);

    STlib_initNum(&w_ammo[3], ST_AMMO3X, ST_AMMO3Y, shortnum, &plyr->ammo[3], &st_statusbaron,
                  ST_AMMO3WIDTH);

    // max ammo count (all four kinds)
    STlib_initNum(&w_maxammo[0], ST_MAXAMMO0X, ST_MAXAMMO0Y, shortnum, &plyr->maxammo[0],
                  &st_statusbaron, ST_MAXAMMO0WIDTH);

    STlib_initNum(&w_maxammo[1], ST_MAXAMMO1X, ST_MAXAMMO1Y, shortnum, &plyr->maxammo[1],
                  &st_statusbaron, ST_MAXAMMO1WIDTH);

    STlib_initNum(&w_maxammo[2], ST_MAXAMMO2X, ST_MAXAMMO2Y, shortnum, &plyr->maxammo[2],
                  &st_statusbaron, ST_MAXAMMO2WIDTH);

    STlib_initNum(&w_maxammo[3], ST_MAXAMMO3X, ST_MAXAMMO3Y, shortnum, &plyr->maxammo[3],
                  &st_statusbaron, ST_MAXAMMO3WIDTH);
}

static boolean st_stopped = true;


void ST_Start()
{
    if (!st_stopped)
        ST_Stop();

    ST_initData();
    ST_createWidgets();
    st_stopped = false;
}

static void ST_Stop()
{
    if (st_stopped)
        return;

    I_SetPalette(W_CacheLumpNumAs<const byte>(lu_palette, PU_CACHE));

    st_stopped = true;
}

void ST_Init()
{
    veryfirsttime = 0;
    ST_loadData();
    SB_Load();
    V_SetScreen(ST_BG, Z_NewArray<byte>(MAXSCREENPITCH * ST_HEIGHT, PU_STATIC));
}

// A game's, gone with it (core/per_game.h).
PER_GAME(veryfirsttime, st_chatstate, st_gamestate, st_chat, st_cursoron, keys, keyboxes,
         cheat_ammo, cheat_clev, lu_palette, st_fragson, st_oldchat, st_palette, st_stopped,
         w_keyboxes, cheat_mypos, tallpercent, cheat_noclip, st_armsowned, st_facecount,
         st_faceindex, st_firsttime, st_oldhealth, cheat_god_seq, cheat_mus_seq, cheat_powerup,
         st_fragscount, st_msgcounter, cheat_ammo_seq, cheat_choppers, cheat_clev_seq,
         st_statusbaron, cheat_ammonokey, cheat_mypos_seq, oldweaponsowned, st_randomnumber,
         cheat_noclip_seq, st_notdeathmatch, cheat_powerup_seq, cheat_choppers_seq,
         cheat_ammonokey_seq, cheat_commercial_noclip, cheat_commercial_noclip_seq, arms, plyr,
         sbar, faces, armsbg, w_ammo, w_arms, tallnum, w_armor, w_faces, w_frags, w_ready, faceback,
         shortnum, st_clock, w_armsbg, w_health, cheat_god, cheat_mus, st_armson, w_maxammo);

} // namespace engine
