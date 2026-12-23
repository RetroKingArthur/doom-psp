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
//	Intermission screens.
//
//-----------------------------------------------------------------------------

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>

#include "core/z_zone.h"
#include "core/per_game.h"

#include "core/m_random.h"
#include "core/m_swap.h"

#include "sys/i_net.h"
#include "sys/i_system.h"

#include "wad/w_wad.h"

#include "game/g_game.h"

#include "render/r_local.h"
#include "sound/s_sound.h"

#include "core/doomstat.h"

// Data.
#include "core/sounds.h"

// Needs access to LFB.
#include "render/v_video.h"

#include "ui/wi_stuff.h"
#include "ui/hu_stuff.h"
#include "game/g_mapinfo.h"
#include "game/g_session.h"
#include "game/g_demo.h"
#include "ui/wi_interlevel.h"

namespace engine {


//
// Data needed to add patches to full screen intermission pics.
// Patches are statistics messages, and animations.
// Loads of by-pixel layout and placement, offsets etc.
//


//
// Different vetween registered DOOM (1994) and
//  Ultimate DOOM - Final edition (retail, 1995?).
// This is supposedly ignored for commercial
//  release (aka DOOM II), which had 34 maps
//  in one episode. So there.
constexpr auto NUMEPISODES = 4;
constexpr auto NUMMAPS = 9;


// in tics
//U #define PAUSELEN		(TICRATE*2)
//U #define SCORESTEP		100
//U #define ANIMPERIOD		32
// pixel distance from "(YOU)" to "PLAYER N"
//U #define STARDIST		10
//U #define WK 1


// GLOBAL LOCATIONS
constexpr auto WI_TITLEY = 2;
constexpr auto WI_SPACINGY = 33;

// SINGPLE-PLAYER STUFF
constexpr auto SP_STATSX = 50;
constexpr auto SP_STATSY = 50;

constexpr auto SP_TIMEX = 16;
constexpr auto SP_TIMEY = (ORIGHEIGHT - 32);


// NET GAME STUFF
constexpr auto NG_STATSY = 50;

constexpr auto NG_SPACINGX = 64;


// DEATHMATCH STUFF
constexpr auto DM_MATRIXX = 42;
constexpr auto DM_MATRIXY = 68;

constexpr auto DM_SPACINGX = 40;

constexpr auto DM_TOTALSX = 269;

constexpr auto DM_KILLERSX = 10;
constexpr auto DM_KILLERSY = 100;
constexpr auto DM_VICTIMSX = 5;
constexpr auto DM_VICTIMSY = 50;


enum animenum_t
{
    ANIM_ALWAYS,
    ANIM_RANDOM,
    ANIM_LEVEL
};

struct point_t
{
    int x;
    int y;
};


//
// Animation.
// There is another anim_t used in p_spec.
//
struct anim_t
{
    animenum_t type;

    // period in tics between animations
    int period;

    // number of animation frames
    int nanims;

    // location of animation
    point_t loc;

    // ALWAYS: n/a,
    // RANDOM: period deviation (<256),
    // LEVEL: level
    int data1;

    // ALWAYS: n/a,
    // RANDOM: random base period,
    // LEVEL: n/a
    int data2;

    // actual graphics for frames of animations
    patch_t* p[3];

    // following must be initialized to zero before use!

    // next value of bcnt (used in conjunction with period)
    int nexttic;

    // last drawn animation frame
    int lastdrawn;

    // next frame number to animate
    int ctr;

    // used by RANDOM and LEVEL when animating
    int state;
};


static point_t lnodes[NUMEPISODES][NUMMAPS] = {// Episode 0 World Map
                                               {
                                                   {185, 164}, // location of level 0 (CJ)
                                                   {148, 143}, // location of level 1 (CJ)
                                                   {69, 122},  // location of level 2 (CJ)
                                                   {209, 102}, // location of level 3 (CJ)
                                                   {116, 89},  // location of level 4 (CJ)
                                                   {166, 55},  // location of level 5 (CJ)
                                                   {71, 56},   // location of level 6 (CJ)
                                                   {135, 29},  // location of level 7 (CJ)
                                                   {71, 24}    // location of level 8 (CJ)
                                               },

                                               // Episode 1 World Map should go here
                                               {
                                                   {254, 25},  // location of level 0 (CJ)
                                                   {97, 50},   // location of level 1 (CJ)
                                                   {188, 64},  // location of level 2 (CJ)
                                                   {128, 78},  // location of level 3 (CJ)
                                                   {214, 92},  // location of level 4 (CJ)
                                                   {133, 130}, // location of level 5 (CJ)
                                                   {208, 136}, // location of level 6 (CJ)
                                                   {148, 140}, // location of level 7 (CJ)
                                                   {235, 158}  // location of level 8 (CJ)
                                               },

                                               // Episode 2 World Map should go here
                                               {
                                                   {156, 168}, // location of level 0 (CJ)
                                                   {48, 154},  // location of level 1 (CJ)
                                                   {174, 95},  // location of level 2 (CJ)
                                                   {265, 75},  // location of level 3 (CJ)
                                                   {130, 48},  // location of level 4 (CJ)
                                                   {279, 23},  // location of level 5 (CJ)
                                                   {198, 48},  // location of level 6 (CJ)
                                                   {140, 25},  // location of level 7 (CJ)
                                                   {281, 136}  // location of level 8 (CJ)
                                               }

};


//
// Animation locations for episode 0 (1).
// Using patches saves a lot of space,
//  as they replace 320x200 full screen frames.
//
static anim_t epsd0animinfo[] = {
    {ANIM_ALWAYS, TICRATE / 3, 3, {224, 104}}, {ANIM_ALWAYS, TICRATE / 3, 3, {184, 160}},
    {ANIM_ALWAYS, TICRATE / 3, 3, {112, 136}}, {ANIM_ALWAYS, TICRATE / 3, 3, {72, 112}},
    {ANIM_ALWAYS, TICRATE / 3, 3, {88, 96}},   {ANIM_ALWAYS, TICRATE / 3, 3, {64, 48}},
    {ANIM_ALWAYS, TICRATE / 3, 3, {192, 40}},  {ANIM_ALWAYS, TICRATE / 3, 3, {136, 16}},
    {ANIM_ALWAYS, TICRATE / 3, 3, {80, 16}},   {ANIM_ALWAYS, TICRATE / 3, 3, {64, 24}}};

static anim_t epsd1animinfo[] = {
    {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 1}, {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 2},
    {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 3}, {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 4},
    {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 5}, {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 6},
    {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 7}, {ANIM_LEVEL, TICRATE / 3, 3, {192, 144}, 8},
    {ANIM_LEVEL, TICRATE / 3, 1, {128, 136}, 8}};

static anim_t epsd2animinfo[] = {
    {ANIM_ALWAYS, TICRATE / 3, 3, {104, 168}}, {ANIM_ALWAYS, TICRATE / 3, 3, {40, 136}},
    {ANIM_ALWAYS, TICRATE / 3, 3, {160, 96}},  {ANIM_ALWAYS, TICRATE / 3, 3, {104, 80}},
    {ANIM_ALWAYS, TICRATE / 3, 3, {120, 32}},  {ANIM_ALWAYS, TICRATE / 4, 3, {40, 0}}};

static int NUMANIMS[NUMEPISODES] = {sizeof(epsd0animinfo) / sizeof(anim_t),
                                    sizeof(epsd1animinfo) / sizeof(anim_t),
                                    sizeof(epsd2animinfo) / sizeof(anim_t)};

static anim_t* anims[NUMEPISODES] = {epsd0animinfo, epsd1animinfo, epsd2animinfo};


//
// GENERAL DATA
//

//
// Locally used stuff.
//
constexpr int FB = 0;


// States for single-player


// in seconds
constexpr auto SHOWNEXTLOCDELAY = 4;
//#define SHOWLASTLOCDELAY	SHOWNEXTLOCDELAY


// used to accelerate or skip a stage
static int acceleratestage;

// wbs->pnum
static int me;

// specifies current state
static stateenum_t state;

// contains information passed into intermission
static wbstartstruct_t* wbs;

static wbplayerstruct_t* plrs; // wbs->plyr[]

// used for general timing
static int cnt;

// used for timing of background animation
static int bcnt;

// signals to refresh everything for one frame
static int firstrefresh;

static int cnt_kills[MAXPLAYERS];
static int cnt_items[MAXPLAYERS];
static int cnt_secret[MAXPLAYERS];
static int cnt_time;
static int cnt_par;
static int cnt_pause;

// # of commercial levels
static int NUMCMAPS;


//
//	GRAPHICS
//

// background (map of levels).
static patch_t* bg;

// A background without the episode map's animations: Doom II's, episodes
// past 3, or UMAPINFO's pictures.
static bool plainBack = false;

// ID24's animated backgrounds (UMAPINFO exitanim / enteranim): leaving the
// map (the stats) and entering the next.
static Interlevel exitAnim;
static Interlevel enterAnim;
static bool haveExitAnim = false;
static bool haveEnterAnim = false;
static InterlevelAnimation interlevelAnimation;

// Whether there is an "entering" screen after the stats: the original
// Doom's, or an ID24 enteranim's (not in demos, which were made without).
static bool WI_hasEnteringScreen()
{
    if (wbs->ending)
        return false;
    if (D_Game().gamemode != commercial)
        return true;
    return haveEnterAnim && !G_DemoPlayback() && !G_DemoRecording();
}

// You Are Here graphic
static patch_t* yah[2];

// splat
static patch_t* splat;

// %, : graphics
static patch_t* percent;
static patch_t* colon;

// 0-9 graphic
static patch_t* num[10];

// minus sign
static patch_t* wiminus;

// "Finished!" graphics
static patch_t* finished;

// "Entering" graphic
static patch_t* entering;

// "secret"
static patch_t* sp_secret;

// "Kills", "Scrt", "Items", "Frags"
static patch_t* kills;
static patch_t* secret;
static patch_t* items;
static patch_t* frags;

// Time sucks.
static patch_t* timepatch; // "TIME"
static patch_t* par;
static patch_t* sucks;

// "killers", "victims"
static patch_t* killers;
static patch_t* victims;

// "Total", your face, your dead face
static patch_t* total;
static patch_t* star;
static patch_t* bstar;

// "red P[1..MAXPLAYERS]"
static patch_t* p[MAXPLAYERS];

// "gray P[1..MAXPLAYERS]"
static patch_t* bp[MAXPLAYERS];

// Name graphics of each level (centered)
static patch_t** lnames;

//
// CODE
//

// slam background
// UNUSED static unsigned char *background=0;


static void WI_slamBackground()
{
    memcpy(screens[0], screens[1], SCREENPITCH * SCREENHEIGHT);
    V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT);
}

// The original name graphic of map `index` (origin 0), or null: past the
// original maps, or missing from the WADs.
static patch_t* WI_originalName(int index)
{
    const int count = D_Game().gamemode == commercial ? NUMCMAPS : NUMMAPS;
    return lnames && index >= 0 && index < count ? lnames[index] : nullptr;
}

// Text in the HUD font, centred; returns its height.
static int WI_drawText(int y, const std::string& text)
{
    int width = 0;
    int height = 8;
    for (char ch : text) {
        const int c = std::toupper(static_cast<unsigned char>(ch)) - HU_FONTSTART;
        if (c < 0 || c >= HU_FONTSIZE)
            width += 4;
        else {
            width += SHORT(HU_FontChar(c)->width);
            height = std::max<int>(height, SHORT(HU_FontChar(c)->height));
        }
    }
    int x = (ORIGWIDTH - width) / 2;
    for (char ch : text) {
        const int c = std::toupper(static_cast<unsigned char>(ch)) - HU_FONTSTART;
        if (c < 0 || c >= HU_FONTSIZE) {
            x += 4;
            continue;
        }
        V_DrawPatch(x, y, FB, HU_FontChar(c));
        x += SHORT(HU_FontChar(c)->width);
    }
    return height;
}

// A map's name on the intermission: UMAPINFO's levelpic, else its
// levelname in the HUD font, else the original graphic (or the map's name
// when there is none). Returns the height drawn.
static int WI_drawLevelName(int y, const MapInfo* info, int episode, int index)
{
    patch_t* pic = nullptr;
    if (info && !info->levelPic.empty() && W_CheckNumForName(info->levelPic.c_str()) >= 0)
        pic = W_CacheLumpNameAs<patch_t>(info->levelPic.c_str(), PU_CACHE);
    else if (info && !info->levelName.empty())
        return WI_drawText(y, info->levelName);
    else
        pic = WI_originalName(index);
    if (!pic)
        return WI_drawText(y, G_MapName(episode + 1, index + 1));
    V_DrawPatch((ORIGWIDTH - SHORT(pic->width)) / 2, y, FB, pic);
    return SHORT(pic->height);
}

// Draws "<Levelname> Finished!"
static void WI_drawLF()
{
    int y = WI_TITLEY;

    // draw <LevelName>
    const int height = WI_drawLevelName(y, wbs->lastinfo, wbs->epsd, wbs->last);

    // draw "Finished!"
    y += (5 * height) / 4;

    V_DrawPatch((ORIGWIDTH - SHORT(finished->width)) / 2, y, FB, finished);
}


// Draws "Entering <LevelName>"
static void WI_drawEL()
{
    int y = WI_TITLEY;

    // draw "Entering"
    V_DrawPatch((ORIGWIDTH - SHORT(entering->width)) / 2, y, FB, entering);

    // draw level
    y += (5 * SHORT(entering->height)) / 4;

    WI_drawLevelName(y, wbs->nextinfo, wbs->nextep, wbs->next);
}

static void WI_drawOnLnode(int n, patch_t* c[])
{
    int i;
    int left;
    int top;
    int right;
    int bottom;
    boolean fits = false;

    i = 0;
    do {
        left = lnodes[wbs->epsd][n].x - SHORT(c[i]->leftoffset);
        top = lnodes[wbs->epsd][n].y - SHORT(c[i]->topoffset);
        right = left + SHORT(c[i]->width);
        bottom = top + SHORT(c[i]->height);

        if (left >= 0 && right < ORIGWIDTH && top >= 0 && bottom < SCREENHEIGHT) {
            fits = true;
        } else {
            i++;
        }
    } while (!fits && i != 2);

    if (fits && i < 2) {
        V_DrawPatch(lnodes[wbs->epsd][n].x, lnodes[wbs->epsd][n].y, FB, c[i]);
    } else {
        // DEBUG
        I_Printf("Could not place patch on level %d", n + 1);
    }
}


static void WI_initAnimatedBack()
{
    int i;
    anim_t* a;

    // ID24's: for the stats, the map left's; for "entering", the next's.
    interlevelAnimation.clear();
    const bool entering = state != StatCount;
    if (entering ? haveEnterAnim : haveExitAnim) {
        InterlevelContext context;
        context.entering = entering;
        context.map = (entering ? wbs->next : wbs->last) + 1;
        context.episode = (entering ? wbs->nextep : wbs->epsd) + 1;
        context.didSecret = wbs->didsecret;
        interlevelAnimation.start(entering ? enterAnim : exitAnim, context);
    }

    if (D_Game().gamemode == commercial)
        return;

    if (plainBack)
        return;

    for (i = 0; i < NUMANIMS[wbs->epsd]; i++) {
        a = &anims[wbs->epsd][i];

        // init variables
        a->ctr = -1;

        // specify the next time to draw it
        if (a->type == ANIM_ALWAYS)
            a->nexttic = bcnt + 1 + (M_Random() % a->period);
        else if (a->type == ANIM_RANDOM)
            a->nexttic = bcnt + 1 + a->data2 + (M_Random() % a->data1);
        else if (a->type == ANIM_LEVEL)
            a->nexttic = bcnt + 1;
    }
}

static void WI_updateAnimatedBack()
{
    int i;
    anim_t* a;

    interlevelAnimation.tick();

    if (D_Game().gamemode == commercial)
        return;

    if (plainBack)
        return;

    for (i = 0; i < NUMANIMS[wbs->epsd]; i++) {
        a = &anims[wbs->epsd][i];

        if (bcnt == a->nexttic) {
            switch (a->type) {
            case ANIM_ALWAYS:
                if (++a->ctr >= a->nanims)
                    a->ctr = 0;
                a->nexttic = bcnt + a->period;
                break;

            case ANIM_RANDOM:
                a->ctr++;
                if (a->ctr == a->nanims) {
                    a->ctr = -1;
                    a->nexttic = bcnt + a->data2 + (M_Random() % a->data1);
                } else
                    a->nexttic = bcnt + a->period;
                break;

            case ANIM_LEVEL:
                // gawd-awful hack for level anims
                if (!(state == StatCount && i == 7) && wbs->next == a->data1) {
                    a->ctr++;
                    if (a->ctr == a->nanims)
                        a->ctr--;
                    a->nexttic = bcnt + a->period;
                }
                break;
            }
        }
    }
}

static void WI_drawAnimatedBack()
{
    int i;
    anim_t* a;

    interlevelAnimation.draw();

    // (linuxdoom tested the enum constant `commercial` here, which is always
    //  true, so the Doom 1 intermission animations were never drawn.)
    if (D_Game().gamemode == commercial)
        return;

    if (plainBack)
        return;

    for (i = 0; i < NUMANIMS[wbs->epsd]; i++) {
        a = &anims[wbs->epsd][i];

        if (a->ctr >= 0)
            V_DrawPatch(a->loc.x, a->loc.y, FB, a->p[a->ctr]);
    }
}

//
// Draws a number.
// If digits > 0, then use that many digits minimum,
//  otherwise only use as many as necessary.
// Returns new x position.
//

static int WI_drawNum(int x, int y, int n, int digits)
{
    int fontwidth = SHORT(num[0]->width);
    int neg;
    int temp;

    if (digits < 0) {
        if (!n) {
            // make variable-length zeros 1 digit long
            digits = 1;
        } else {
            // figure out # of digits in #
            digits = 0;
            temp = n;

            while (temp) {
                temp /= 10;
                digits++;
            }
        }
    }

    neg = n < 0;
    if (neg)
        n = -n;

    // if non-number, do not draw it
    if (n == 1994)
        return 0;

    // draw the new number
    while (digits--) {
        x -= fontwidth;
        V_DrawPatch(x, y, FB, num[n % 10]);
        n /= 10;
    }

    // draw a minus sign if necessary
    if (neg)
        V_DrawPatch(x -= 8, y, FB, wiminus);

    return x;
}

static void WI_drawPercent(int x, int y, int p)
{
    if (p < 0)
        return;

    V_DrawPatch(x, y, FB, percent);
    WI_drawNum(x, y, p, -1);
}


//
// Display level completion time and par,
//  or "sucks" message if overflow.
//
static void WI_drawTime(int x, int y, int t)
{
    int div;
    int n;

    if (t < 0)
        return;

    if (t <= 61 * 59) {
        div = 1;

        do {
            n = (t / div) % 60;
            x = WI_drawNum(x, y, n, 2) - SHORT(colon->width);
            div *= 60;

            // draw
            if (div == 60 || t / div)
                V_DrawPatch(x, y, FB, colon);

        } while (t / div);
    } else {
        // "sucks"
        V_DrawPatch(x - SHORT(sucks->width), y, FB, sucks);
    }
}


static void WI_unloadData();

static void WI_End()
{
    WI_unloadData();
}

// The "entering" screen's background: UMAPINFO's enterpic for the next map;
// otherwise the one shown (the map left's exitpic, by default).
static void WI_enteringBackground()
{
    if (haveEnterAnim && !enterAnim.background.empty() &&
        W_CheckNumForName(enterAnim.background.c_str()) >= 0) {
        V_DrawPatch(0, 0, 1, W_CacheLumpNameAs<patch_t>(enterAnim.background.c_str(), PU_CACHE));
        plainBack = true;
        return;
    }
    if (wbs->nextinfo && !wbs->nextinfo->enterPic.empty() &&
        W_CheckNumForName(wbs->nextinfo->enterPic.c_str()) >= 0) {
        V_DrawPatch(0, 0, 1, W_CacheLumpNameAs<patch_t>(wbs->nextinfo->enterPic.c_str(), PU_CACHE));
        plainBack = true;
    }
}

static void WI_initNoState()
{
    WI_enteringBackground();
    state = NoState;
    acceleratestage = 0;
    cnt = 10;
}

static void WI_updateNoState()
{
    WI_updateAnimatedBack();

    if (!--cnt) {
        WI_End();
        G_WorldDone();
    }
}

static boolean snl_pointeron = false;


static void WI_initShowNextLoc()
{
    WI_enteringBackground();
    if (haveEnterAnim && !enterAnim.music.empty())
        S_ChangeMusicLump(enterAnim.music.c_str(), true);
    state = ShowNextLoc;
    acceleratestage = 0;
    cnt = SHOWNEXTLOCDELAY * TICRATE;

    WI_initAnimatedBack();
}

static void WI_updateShowNextLoc()
{
    WI_updateAnimatedBack();

    if (!--cnt || acceleratestage)
        WI_initNoState();
    else
        snl_pointeron = (cnt & 31) < 20;
}

static void WI_drawShowNextLoc()
{
    int i;
    int last;

    WI_slamBackground();

    // draw animated background
    WI_drawAnimatedBack();

    if (D_Game().gamemode != commercial) {
        // The episode map with its splats: the original episodes, staying
        // in the episode, on the original background.
        if (plainBack || wbs->nextep != wbs->epsd || wbs->last > 8 || wbs->next > 8) {
            WI_drawEL();
            return;
        }

        last = (wbs->last == 8) ? wbs->next - 1 : wbs->last;

        // draw a splat on taken cities.
        for (i = 0; i <= last; i++)
            WI_drawOnLnode(i, &splat);

        // splat the secret level?
        if (wbs->didsecret)
            WI_drawOnLnode(8, &splat);

        // draw flashing ptr
        if (snl_pointeron)
            WI_drawOnLnode(wbs->next, yah);
    }

    // draws which level you are entering..
    if ((D_Game().gamemode != commercial) || wbs->next != 30)
        WI_drawEL();
}

static void WI_drawNoState()
{
    snl_pointeron = true;
    WI_drawShowNextLoc();
}

static int WI_fragSum(int playernum)
{
    int i;
    int frags = 0;

    for (i = 0; i < MAXPLAYERS; i++) {
        if (G_Session().playeringame[i] && i != playernum) {
            frags += plrs[playernum].frags[i];
        }
    }


    // JDC hack - negative frags.
    frags -= plrs[playernum].frags[playernum];
    // UNUSED if (frags < 0)
    // 	frags = 0;

    return frags;
}


static int dm_state;
static int dm_frags[MAXPLAYERS][MAXPLAYERS];
static int dm_totals[MAXPLAYERS];


static void WI_initDeathmatchStats()
{
    int i;
    int j;

    state = StatCount;
    acceleratestage = 0;
    dm_state = 1;

    cnt_pause = TICRATE;

    for (i = 0; i < MAXPLAYERS; i++) {
        if (G_Session().playeringame[i]) {
            for (j = 0; j < MAXPLAYERS; j++)
                if (G_Session().playeringame[j])
                    dm_frags[i][j] = 0;

            dm_totals[i] = 0;
        }
    }

    WI_initAnimatedBack();
}


static void WI_updateDeathmatchStats()
{
    int i;
    int j;

    boolean stillticking;

    WI_updateAnimatedBack();

    if (acceleratestage && dm_state != 4) {
        acceleratestage = 0;

        for (i = 0; i < MAXPLAYERS; i++) {
            if (G_Session().playeringame[i]) {
                for (j = 0; j < MAXPLAYERS; j++)
                    if (G_Session().playeringame[j])
                        dm_frags[i][j] = plrs[i].frags[j];

                dm_totals[i] = WI_fragSum(i);
            }
        }


        S_StartSound(nullptr, sfx_barexp);
        dm_state = 4;
    }


    if (dm_state == 2) {
        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        stillticking = false;

        for (i = 0; i < MAXPLAYERS; i++) {
            if (G_Session().playeringame[i]) {
                for (j = 0; j < MAXPLAYERS; j++) {
                    if (G_Session().playeringame[j] && dm_frags[i][j] != plrs[i].frags[j]) {
                        if (plrs[i].frags[j] < 0)
                            dm_frags[i][j]--;
                        else
                            dm_frags[i][j]++;

                        if (dm_frags[i][j] > 99)
                            dm_frags[i][j] = 99;

                        if (dm_frags[i][j] < -99)
                            dm_frags[i][j] = -99;

                        stillticking = true;
                    }
                }
                dm_totals[i] = WI_fragSum(i);

                if (dm_totals[i] > 99)
                    dm_totals[i] = 99;

                if (dm_totals[i] < -99)
                    dm_totals[i] = -99;
            }
        }
        if (!stillticking) {
            S_StartSound(nullptr, sfx_barexp);
            dm_state++;
        }

    } else if (dm_state == 4) {
        if (acceleratestage) {
            S_StartSound(nullptr, sfx_slop);

            if (!WI_hasEnteringScreen())
                WI_initNoState();
            else
                WI_initShowNextLoc();
        }
    } else if (dm_state & 1) {
        if (!--cnt_pause) {
            dm_state++;
            cnt_pause = TICRATE;
        }
    }
}


static void WI_drawDeathmatchStats()
{
    int i;
    int j;
    int x;
    int y;
    int w;

    int lh; // line height

    lh = WI_SPACINGY;

    WI_slamBackground();

    // draw animated background
    WI_drawAnimatedBack();
    WI_drawLF();

    // draw stat titles (top line)
    V_DrawPatch(DM_TOTALSX - SHORT(total->width) / 2, DM_MATRIXY - WI_SPACINGY + 10, FB, total);

    V_DrawPatch(DM_KILLERSX, DM_KILLERSY, FB, killers);
    V_DrawPatch(DM_VICTIMSX, DM_VICTIMSY, FB, victims);

    // draw P?
    x = DM_MATRIXX + DM_SPACINGX;
    y = DM_MATRIXY;

    for (i = 0; i < MAXPLAYERS; i++) {
        if (G_Session().playeringame[i]) {
            // Their own icon (network games), else their colour's head.
            patch_t* const icon = I_NetPlayerIcon(i);
            patch_t* const pic = icon ? icon : p[i];
            V_DrawPatch(x - SHORT(pic->width) / 2, DM_MATRIXY - WI_SPACINGY, FB, pic);

            V_DrawPatch(DM_MATRIXX - SHORT(pic->width) / 2, y, FB, pic);

            if (i == me && !icon) { // (an icon is its own mark)
                V_DrawPatch(x - SHORT(p[i]->width) / 2, DM_MATRIXY - WI_SPACINGY, FB, bstar);

                V_DrawPatch(DM_MATRIXX - SHORT(p[i]->width) / 2, y, FB, star);
            }
        } else {
            // V_DrawPatch(x-SHORT(bp[i]->width)/2,
            //   DM_MATRIXY - WI_SPACINGY, FB, bp[i]);
            // V_DrawPatch(DM_MATRIXX-SHORT(bp[i]->width)/2,
            //   y, FB, bp[i]);
        }
        x += DM_SPACINGX;
        y += WI_SPACINGY;
    }

    // draw stats
    y = DM_MATRIXY + 10;
    w = SHORT(num[0]->width);

    for (i = 0; i < MAXPLAYERS; i++) {
        x = DM_MATRIXX + DM_SPACINGX;

        if (G_Session().playeringame[i]) {
            for (j = 0; j < MAXPLAYERS; j++) {
                if (G_Session().playeringame[j])
                    WI_drawNum(x + w, y, dm_frags[i][j], 2);

                x += DM_SPACINGX;
            }
            WI_drawNum(DM_TOTALSX + w, y, dm_totals[i], 2);
        }
        y += WI_SPACINGY;
    }
}

static int cnt_frags[MAXPLAYERS];
static int dofrags;
static int ng_state;

// Left edge of the netgame stats; it moves right when frags are not shown.
static int NG_STATSX()
{
    return 32 + SHORT(star->width) / 2 + 32 * !dofrags;
}

static void WI_initNetgameStats()
{
    int i;

    state = StatCount;
    acceleratestage = 0;
    ng_state = 1;

    cnt_pause = TICRATE;

    for (i = 0; i < MAXPLAYERS; i++) {
        if (!G_Session().playeringame[i])
            continue;

        cnt_kills[i] = cnt_items[i] = cnt_secret[i] = cnt_frags[i] = 0;

        dofrags += WI_fragSum(i);
    }

    dofrags = !!dofrags;

    WI_initAnimatedBack();
}


static void WI_updateNetgameStats()
{
    int i;
    int fsum;

    boolean stillticking;

    WI_updateAnimatedBack();

    if (acceleratestage && ng_state != 10) {
        acceleratestage = 0;

        for (i = 0; i < MAXPLAYERS; i++) {
            if (!G_Session().playeringame[i])
                continue;

            cnt_kills[i] = (plrs[i].skills * 100) / wbs->maxkills;
            cnt_items[i] = (plrs[i].sitems * 100) / wbs->maxitems;
            cnt_secret[i] = (plrs[i].ssecret * 100) / wbs->maxsecret;

            if (dofrags)
                cnt_frags[i] = WI_fragSum(i);
        }
        S_StartSound(nullptr, sfx_barexp);
        ng_state = 10;
    }

    if (ng_state == 2) {
        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        stillticking = false;

        for (i = 0; i < MAXPLAYERS; i++) {
            if (!G_Session().playeringame[i])
                continue;

            cnt_kills[i] += 2;

            if (cnt_kills[i] >= (plrs[i].skills * 100) / wbs->maxkills)
                cnt_kills[i] = (plrs[i].skills * 100) / wbs->maxkills;
            else
                stillticking = true;
        }

        if (!stillticking) {
            S_StartSound(nullptr, sfx_barexp);
            ng_state++;
        }
    } else if (ng_state == 4) {
        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        stillticking = false;

        for (i = 0; i < MAXPLAYERS; i++) {
            if (!G_Session().playeringame[i])
                continue;

            cnt_items[i] += 2;
            if (cnt_items[i] >= (plrs[i].sitems * 100) / wbs->maxitems)
                cnt_items[i] = (plrs[i].sitems * 100) / wbs->maxitems;
            else
                stillticking = true;
        }
        if (!stillticking) {
            S_StartSound(nullptr, sfx_barexp);
            ng_state++;
        }
    } else if (ng_state == 6) {
        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        stillticking = false;

        for (i = 0; i < MAXPLAYERS; i++) {
            if (!G_Session().playeringame[i])
                continue;

            cnt_secret[i] += 2;

            if (cnt_secret[i] >= (plrs[i].ssecret * 100) / wbs->maxsecret)
                cnt_secret[i] = (plrs[i].ssecret * 100) / wbs->maxsecret;
            else
                stillticking = true;
        }

        if (!stillticking) {
            S_StartSound(nullptr, sfx_barexp);
            ng_state += 1 + 2 * !dofrags;
        }
    } else if (ng_state == 8) {
        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        stillticking = false;

        for (i = 0; i < MAXPLAYERS; i++) {
            if (!G_Session().playeringame[i])
                continue;

            cnt_frags[i] += 1;

            fsum = WI_fragSum(i);
            if (cnt_frags[i] >= fsum)
                cnt_frags[i] = fsum;
            else
                stillticking = true;
        }

        if (!stillticking) {
            S_StartSound(nullptr, sfx_pldeth);
            ng_state++;
        }
    } else if (ng_state == 10) {
        if (acceleratestage) {
            S_StartSound(nullptr, sfx_sgcock);
            if (!WI_hasEnteringScreen())
                WI_initNoState();
            else
                WI_initShowNextLoc();
        }
    } else if (ng_state & 1) {
        if (!--cnt_pause) {
            ng_state++;
            cnt_pause = TICRATE;
        }
    }
}


static void WI_drawNetgameStats()
{
    int i;
    int x;
    int y;
    int pwidth = SHORT(percent->width);

    WI_slamBackground();

    // draw animated background
    WI_drawAnimatedBack();

    WI_drawLF();

    // draw stat titles (top line)
    V_DrawPatch(NG_STATSX() + NG_SPACINGX - SHORT(kills->width), NG_STATSY, FB, kills);

    V_DrawPatch(NG_STATSX() + 2 * NG_SPACINGX - SHORT(items->width), NG_STATSY, FB, items);

    V_DrawPatch(NG_STATSX() + 3 * NG_SPACINGX - SHORT(secret->width), NG_STATSY, FB, secret);

    if (dofrags)
        V_DrawPatch(NG_STATSX() + 4 * NG_SPACINGX - SHORT(frags->width), NG_STATSY, FB, frags);

    // draw stats
    y = NG_STATSY + SHORT(kills->height);

    for (i = 0; i < MAXPLAYERS; i++) {
        if (!G_Session().playeringame[i])
            continue;

        x = NG_STATSX();
        // Their own icon (network games), else their colour's head.
        patch_t* const icon = I_NetPlayerIcon(i);
        patch_t* const pic = icon ? icon : p[i];
        V_DrawPatch(x - SHORT(pic->width), y, FB, pic);

        if (i == me && !icon) // (an icon is its own mark)
            V_DrawPatch(x - SHORT(pic->width), y, FB, star);

        x += NG_SPACINGX;
        WI_drawPercent(x - pwidth, y + 10, cnt_kills[i]);
        x += NG_SPACINGX;
        WI_drawPercent(x - pwidth, y + 10, cnt_items[i]);
        x += NG_SPACINGX;
        WI_drawPercent(x - pwidth, y + 10, cnt_secret[i]);
        x += NG_SPACINGX;

        if (dofrags)
            WI_drawNum(x, y + 10, cnt_frags[i], -1);

        y += WI_SPACINGY;
    }
}

static int sp_state;

static void WI_initStats()
{
    state = StatCount;
    acceleratestage = 0;
    sp_state = 1;
    cnt_kills[0] = cnt_items[0] = cnt_secret[0] = -1;
    cnt_time = cnt_par = -1;
    cnt_pause = TICRATE;

    WI_initAnimatedBack();
}

static void WI_updateStats()
{
    WI_updateAnimatedBack();

    if (acceleratestage && sp_state != 10) {
        acceleratestage = 0;
        cnt_kills[0] = (plrs[me].skills * 100) / wbs->maxkills;
        cnt_items[0] = (plrs[me].sitems * 100) / wbs->maxitems;
        cnt_secret[0] = (plrs[me].ssecret * 100) / wbs->maxsecret;
        cnt_time = plrs[me].stime / TICRATE;
        cnt_par = wbs->partime / TICRATE;
        S_StartSound(nullptr, sfx_barexp);
        sp_state = 10;
    }

    if (sp_state == 2) {
        cnt_kills[0] += 2;

        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        if (cnt_kills[0] >= (plrs[me].skills * 100) / wbs->maxkills) {
            cnt_kills[0] = (plrs[me].skills * 100) / wbs->maxkills;
            S_StartSound(nullptr, sfx_barexp);
            sp_state++;
        }
    } else if (sp_state == 4) {
        cnt_items[0] += 2;

        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        if (cnt_items[0] >= (plrs[me].sitems * 100) / wbs->maxitems) {
            cnt_items[0] = (plrs[me].sitems * 100) / wbs->maxitems;
            S_StartSound(nullptr, sfx_barexp);
            sp_state++;
        }
    } else if (sp_state == 6) {
        cnt_secret[0] += 2;

        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        if (cnt_secret[0] >= (plrs[me].ssecret * 100) / wbs->maxsecret) {
            cnt_secret[0] = (plrs[me].ssecret * 100) / wbs->maxsecret;
            S_StartSound(nullptr, sfx_barexp);
            sp_state++;
        }
    }

    else if (sp_state == 8) {
        if (!(bcnt & 3))
            S_StartSound(nullptr, sfx_pistol);

        cnt_time += 3;

        if (cnt_time >= plrs[me].stime / TICRATE)
            cnt_time = plrs[me].stime / TICRATE;

        cnt_par += 3;

        if (cnt_par >= wbs->partime / TICRATE) {
            cnt_par = wbs->partime / TICRATE;

            if (cnt_time >= plrs[me].stime / TICRATE) {
                S_StartSound(nullptr, sfx_barexp);
                sp_state++;
            }
        }
    } else if (sp_state == 10) {
        if (acceleratestage) {
            S_StartSound(nullptr, sfx_sgcock);

            if (!WI_hasEnteringScreen())
                WI_initNoState();
            else
                WI_initShowNextLoc();
        }
    } else if (sp_state & 1) {
        if (!--cnt_pause) {
            sp_state++;
            cnt_pause = TICRATE;
        }
    }
}

static void WI_drawStats()
{
    // line height
    int lh;

    lh = (3 * SHORT(num[0]->height)) / 2;

    WI_slamBackground();

    // draw animated background
    WI_drawAnimatedBack();

    WI_drawLF();

    V_DrawPatch(SP_STATSX, SP_STATSY, FB, kills);
    WI_drawPercent(ORIGWIDTH - SP_STATSX, SP_STATSY, cnt_kills[0]);

    V_DrawPatch(SP_STATSX, SP_STATSY + lh, FB, items);
    WI_drawPercent(ORIGWIDTH - SP_STATSX, SP_STATSY + lh, cnt_items[0]);

    V_DrawPatch(SP_STATSX, SP_STATSY + 2 * lh, FB, sp_secret);
    WI_drawPercent(ORIGWIDTH - SP_STATSX, SP_STATSY + 2 * lh, cnt_secret[0]);

    V_DrawPatch(SP_TIMEX, SP_TIMEY, FB, timepatch);
    WI_drawTime(ORIGWIDTH / 2 - SP_TIMEX, SP_TIMEY, cnt_time);

    if (wbs->epsd < 3) {
        V_DrawPatch(ORIGWIDTH / 2 + SP_TIMEX, SP_TIMEY, FB, par);
        WI_drawTime(ORIGWIDTH - SP_TIMEX, SP_TIMEY, cnt_par);
    }
}

static void WI_checkForAccelerate()
{
    int i;
    player_t* player;

    // check for button presses to skip delays
    for (i = 0, player = players; i < MAXPLAYERS; i++, player++) {
        if (G_Session().playeringame[i]) {
            if (player->cmd.buttons & BT_ATTACK) {
                if (!player->attackdown)
                    acceleratestage = 1;
                player->attackdown = true;
            } else
                player->attackdown = false;
            if (player->cmd.buttons & BT_USE) {
                if (!player->usedown)
                    acceleratestage = 1;
                player->usedown = true;
            } else
                player->usedown = false;
        }
    }
}


// Updates stuff each tick
void WI_Ticker()
{
    const V_TallPage page; // (backgrounds made here too)
    // counter for general background animation
    bcnt++;

    if (bcnt == 1) {
        // intermission music (an ID24 exitanim's own first)
        if (haveExitAnim && !exitAnim.music.empty() &&
            S_ChangeMusicLump(exitAnim.music.c_str(), true)) {
        } else if (D_Game().gamemode == commercial)
            S_ChangeMusic(mus_dm2int, true);
        else
            S_ChangeMusic(mus_inter, true);
    }

    WI_checkForAccelerate();

    switch (state) {
    case StatCount:
        if (G_Session().deathmatch)
            WI_updateDeathmatchStats();
        else if (G_Session().netgame)
            WI_updateNetgameStats();
        else
            WI_updateStats();
        break;

    case ShowNextLoc:
        WI_updateShowNextLoc();
        break;

    case NoState:
        WI_updateNoState();
        break;
    }
}

static void WI_loadData()
{
    int i;
    int j;
    char name[9];
    anim_t* a;

    if (D_Game().gamemode == commercial)
        std::snprintf(name, sizeof(name), "%s", "INTERPIC");
    else
        snprintf(name, sizeof(name), "WIMAP%d", wbs->epsd);

    if (wbs->epsd >= 3) // Ultimate Doom's episode 4, UMAPINFO's later ones
        std::snprintf(name, sizeof(name), "%s", "INTERPIC");

    // background: UMAPINFO's exitpic replaces it (and the animations), and
    // an ID24 exitanim's background that
    plainBack = D_Game().gamemode == commercial || wbs->epsd > 2;
    if (wbs->lastinfo && !wbs->lastinfo->exitPic.empty() &&
        W_CheckNumForName(wbs->lastinfo->exitPic.c_str()) >= 0) {
        std::snprintf(name, sizeof(name), "%s", wbs->lastinfo->exitPic.c_str());
        plainBack = true;
    }
    haveExitAnim = wbs->lastinfo && !wbs->lastinfo->exitAnim.empty() &&
                   WI_ParseInterlevel(wbs->lastinfo->exitAnim.c_str(), exitAnim);
    haveEnterAnim = wbs->nextinfo && !wbs->nextinfo->enterAnim.empty() &&
                    WI_ParseInterlevel(wbs->nextinfo->enterAnim.c_str(), enterAnim);
    if (haveExitAnim && !exitAnim.background.empty() &&
        W_CheckNumForName(exitAnim.background.c_str()) >= 0) {
        std::snprintf(name, sizeof(name), "%.8s", exitAnim.background.c_str());
        plainBack = true;
    }
    bg = W_CacheLumpNameAs<patch_t>(name, PU_CACHE);
    V_DrawPatch(0, 0, 1, bg);


    // UNUSED unsigned char *pic = screens[1];
    // if (gamemode == commercial)
    // {
    // darken the background image
    // while (pic != screens[1] + SCREENHEIGHT*SCREENWIDTH)
    // {
    //   *pic = colormaps[256*25 + *pic];
    //   pic++;
    // }
    //}

    if (D_Game().gamemode == commercial) {
        NUMCMAPS = 32;
        lnames = Z_NewArray<patch_t*>(NUMCMAPS, PU_STATIC);
        for (i = 0; i < NUMCMAPS; i++) {
            snprintf(name, sizeof(name), "CWILV%2.2d", i);
            lnames[i] = W_CheckNumForName(name) >= 0 ? W_CacheLumpNameAs<patch_t>(name, PU_STATIC)
                                                     : nullptr;
        }
    } else {
        lnames = Z_NewArray<patch_t*>(NUMMAPS, PU_STATIC);
        for (i = 0; i < NUMMAPS; i++) {
            snprintf(name, sizeof(name), "WILV%d%d", wbs->epsd, i);
            lnames[i] = W_CheckNumForName(name) >= 0 ? W_CacheLumpNameAs<patch_t>(name, PU_STATIC)
                                                     : nullptr;
        }

        // you are here
        yah[0] = W_CacheLumpNameAs<patch_t>("WIURH0", PU_STATIC);

        // you are here (alt.)
        yah[1] = W_CacheLumpNameAs<patch_t>("WIURH1", PU_STATIC);

        // splat
        splat = W_CacheLumpNameAs<patch_t>("WISPLAT", PU_STATIC);

        if (wbs->epsd < 3) {
            for (j = 0; j < NUMANIMS[wbs->epsd]; j++) {
                a = &anims[wbs->epsd][j];
                for (i = 0; i < a->nanims; i++) {
                    // MONDO HACK!
                    if (wbs->epsd != 1 || j != 8) {
                        // animations
                        snprintf(name, sizeof(name), "WIA%d%.2d%.2d", wbs->epsd, j, i);
                        a->p[i] = W_CacheLumpNameAs<patch_t>(name, PU_STATIC);
                    } else {
                        // HACK ALERT!
                        a->p[i] = anims[1][4].p[i];
                    }
                }
            }
        }
    }

    // More hacks on minus sign.
    wiminus = W_CacheLumpNameAs<patch_t>("WIMINUS", PU_STATIC);

    for (i = 0; i < 10; i++) {
        // numbers 0-9
        snprintf(name, sizeof(name), "WINUM%d", i);
        num[i] = W_CacheLumpNameAs<patch_t>(name, PU_STATIC);
    }

    // percent sign
    percent = W_CacheLumpNameAs<patch_t>("WIPCNT", PU_STATIC);

    // "finished"
    finished = W_CacheLumpNameAs<patch_t>("WIF", PU_STATIC);

    // "entering"
    entering = W_CacheLumpNameAs<patch_t>("WIENTER", PU_STATIC);

    // "kills"
    kills = W_CacheLumpNameAs<patch_t>("WIOSTK", PU_STATIC);

    // "scrt"
    secret = W_CacheLumpNameAs<patch_t>("WIOSTS", PU_STATIC);

    // "secret"
    sp_secret = W_CacheLumpNameAs<patch_t>("WISCRT2", PU_STATIC);

    // Yuck.
    if (D_Game().language == french) {
        // "items"
        if (G_Session().netgame && !G_Session().deathmatch)
            items = W_CacheLumpNameAs<patch_t>("WIOBJ", PU_STATIC);
        else
            items = W_CacheLumpNameAs<patch_t>("WIOSTI", PU_STATIC);
    } else
        items = W_CacheLumpNameAs<patch_t>("WIOSTI", PU_STATIC);

    // "frgs"
    frags = W_CacheLumpNameAs<patch_t>("WIFRGS", PU_STATIC);

    // ":"
    colon = W_CacheLumpNameAs<patch_t>("WICOLON", PU_STATIC);

    // "time"
    timepatch = W_CacheLumpNameAs<patch_t>("WITIME", PU_STATIC);

    // "sucks"
    sucks = W_CacheLumpNameAs<patch_t>("WISUCKS", PU_STATIC);

    // "par"
    par = W_CacheLumpNameAs<patch_t>("WIPAR", PU_STATIC);

    // "killers" (vertical)
    killers = W_CacheLumpNameAs<patch_t>("WIKILRS", PU_STATIC);

    // "victims" (horiz)
    victims = W_CacheLumpNameAs<patch_t>("WIVCTMS", PU_STATIC);

    // "total"
    total = W_CacheLumpNameAs<patch_t>("WIMSTT", PU_STATIC);

    // your face
    star = W_CacheLumpNameAs<patch_t>("STFST01", PU_STATIC);

    // dead face
    bstar = W_CacheLumpNameAs<patch_t>("STFDEAD0", PU_STATIC);

    for (i = 0; i < MAXPLAYERS; i++) {
        // "1,2,3,4"
        snprintf(name, sizeof(name), "STPB%d", i);
        p[i] = W_CacheLumpNameAs<patch_t>(name, PU_STATIC);

        // "1,2,3,4"
        snprintf(name, sizeof(name), "WIBP%d", i + 1);
        bp[i] = W_CacheLumpNameAs<patch_t>(name, PU_STATIC);
    }
}

static void WI_unloadData()
{
    int i;
    int j;

    Z_ChangeTag(wiminus, PU_CACHE);

    for (i = 0; i < 10; i++)
        Z_ChangeTag(num[i], PU_CACHE);

    if (D_Game().gamemode == commercial) {
        for (i = 0; i < NUMCMAPS; i++)
            if (lnames[i])
                Z_ChangeTag(lnames[i], PU_CACHE);
    } else {
        Z_ChangeTag(yah[0], PU_CACHE);
        Z_ChangeTag(yah[1], PU_CACHE);

        Z_ChangeTag(splat, PU_CACHE);

        for (i = 0; i < NUMMAPS; i++)
            if (lnames[i])
                Z_ChangeTag(lnames[i], PU_CACHE);

        if (wbs->epsd < 3) {
            for (j = 0; j < NUMANIMS[wbs->epsd]; j++) {
                if (wbs->epsd != 1 || j != 8)
                    for (i = 0; i < anims[wbs->epsd][j].nanims; i++)
                        Z_ChangeTag(anims[wbs->epsd][j].p[i], PU_CACHE);
            }
        }
    }

    Z_Free(static_cast<void*>(lnames));

    Z_ChangeTag(percent, PU_CACHE);
    Z_ChangeTag(colon, PU_CACHE);
    Z_ChangeTag(finished, PU_CACHE);
    Z_ChangeTag(entering, PU_CACHE);
    Z_ChangeTag(kills, PU_CACHE);
    Z_ChangeTag(secret, PU_CACHE);
    Z_ChangeTag(sp_secret, PU_CACHE);
    Z_ChangeTag(items, PU_CACHE);
    Z_ChangeTag(frags, PU_CACHE);
    Z_ChangeTag(timepatch, PU_CACHE);
    Z_ChangeTag(sucks, PU_CACHE);
    Z_ChangeTag(par, PU_CACHE);

    Z_ChangeTag(victims, PU_CACHE);
    Z_ChangeTag(killers, PU_CACHE);
    Z_ChangeTag(total, PU_CACHE);
    //  Z_ChangeTag(star, PU_CACHE);
    //  Z_ChangeTag(bstar, PU_CACHE);

    for (i = 0; i < MAXPLAYERS; i++)
        Z_ChangeTag(p[i], PU_CACHE);

    for (i = 0; i < MAXPLAYERS; i++)
        Z_ChangeTag(bp[i], PU_CACHE);
}

void WI_Drawer()
{
    const V_TallPage page;
    switch (state) {
    case StatCount:
        if (G_Session().deathmatch)
            WI_drawDeathmatchStats();
        else if (G_Session().netgame)
            WI_drawNetgameStats();
        else
            WI_drawStats();
        break;

    case ShowNextLoc:
        WI_drawShowNextLoc();
        break;

    case NoState:
        WI_drawNoState();
        break;
    }
}


static void WI_initVariables(wbstartstruct_t* wbstartstruct)
{
    wbs = wbstartstruct;


    acceleratestage = 0;
    cnt = bcnt = 0;
    firstrefresh = 1;
    me = wbs->pnum;
    plrs = wbs->plyr;

    if (!wbs->maxkills)
        wbs->maxkills = 1;

    if (!wbs->maxitems)
        wbs->maxitems = 1;

    if (!wbs->maxsecret)
        wbs->maxsecret = 1;

    // (Episodes past 3 outside Ultimate Doom are folded back, unless
    // UMAPINFO defines the map.)
    if (D_Game().gamemode != retail && !wbs->lastinfo)
        if (wbs->epsd > 2)
            wbs->epsd -= 3;
}

void WI_Start(wbstartstruct_t* wbstartstruct)
{
    const V_TallPage page; // (its background drawn here)
    WI_initVariables(wbstartstruct);
    WI_loadData();

    if (G_Session().deathmatch)
        WI_initDeathmatchStats();
    else if (G_Session().netgame)
        WI_initNetgameStats();
    else
        WI_initStats();
}

// A game's, gone with it (core/per_game.h).
PER_GAME(NUMCMAPS, firstrefresh, bg, kills, killers, cnt_secret, haveExitAnim, epsd0animinfo,
         epsd1animinfo, epsd2animinfo, haveEnterAnim, snl_pointeron, acceleratestage,
         interlevelAnimation, p, bp, me, cnt, num, par, wbs, yah, bcnt, plrs, star, bstar, colon,
         frags, items, splat, state, sucks, total, lnames, secret, cnt_par, dofrags, percent,
         victims, wiminus, cnt_time, dm_frags, dm_state, entering, exitAnim, finished, ng_state,
         sp_state, cnt_frags, cnt_items, cnt_kills, cnt_pause, dm_totals, enterAnim, plainBack,
         sp_secret, timepatch);

} // namespace engine
