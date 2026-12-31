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
// DESCRIPTION:
//  Internally used data structures for virtually everything,
//   key definitions, lots of other stuff.
//
//-----------------------------------------------------------------------------

#pragma once
#include <stdio.h>
#include <string.h>

namespace engine {


//
// Global parameters/defines.
//
// DOOM version
enum
{
    VERSION = 110
};


// Game mode handling - identify IWAD version
//  to handle IWAD dependend animations etc.
enum GameMode_t
{
    shareware,  // DOOM 1 shareware, E1, M9
    registered, // DOOM 1 registered, E3, M27
    commercial, // DOOM 2 retail, E1 M34
    // DOOM 2 german edition not handled
    retail,      // DOOM 1 retail, E4, M36
    indetermined // Well, no IWAD found.
};


// Mission packs - might be useful for TC stuff?
enum GameMission_t
{
    doom,      // DOOM 1
    doom2,     // DOOM 2
    pack_tnt,  // TNT mission pack
    pack_plut, // Plutonia pack
    none
};


// Identify language to use, software localization.
enum Language_t
{
    english,
    french,
    german,
    unknown
};


// If rangecheck is undefined,
// most parameter validation debugging code will not be compiled
#define RANGECHECK

// Do or do not use external soundserver.
// The sndserver binary to be run separately
//  has been introduced by Dave Taylor.
// The integrated sound support is experimental,
//  and unfinished. Default is synchronous.
// Experimental asynchronous timer based is
//  handled by SNDINTR.
constexpr auto SNDSERV = 1;
//#define SNDINTR  1


// This one switches between MIT SHM (no proper mouse)
// and XFree86 DGA (mickey sampling). The original
// linuxdoom used SHM, which is default.
//#define X11_DGA		1


//
// For resize of screen, at start of game.
// It will not work dynamically, see visplanes.
//
constexpr auto BASE_WIDTH = 320;

// It is educational but futile to change this
//  scaling e.g. to 2. Drawing of status bar,
//  menues etc. is tied to the scale implied
//  by the graphics.
constexpr auto SCREEN_MUL = 1;
constexpr auto INV_ASPECT_RATIO = 0.625; // 0.75, ideally

// Defines suck. C sucks.
// C++ might sucks for OOP, but it sure is a better C.
// So there.
// The classic screen's width. The 2D graphics (status bar, menus,
// intermissions, HUD) are placed in its coordinates; in widescreen they
// keep that frame, centred (WIDESCREENDELTA).
constexpr int ORIGWIDTH = 320;
// Widescreen: a 30:17 screen (the PSP's, the Vita's) at Doom's pixel shape
// (320x200 shown at 4:3) is 424 columns; 432 is the nearest a texture row
// allows (16s).
constexpr int WIDESCREENWIDTH = 432;
// NATIVE (SCREEN), and the launcher always: the display's own pixels, a
// frame's pixel a screen's (Video::displaySize, asked as the frame is made:
// I_ApplyVideoOptions), the 2D at its own size in the middle.
// A game's frame at the most: the platform's build's (its display's size;
// the renderer's tables and the status bar's buffer are that big).
#if !defined(DOOM_MAX_SCREEN_WIDTH) || !defined(DOOM_MAX_SCREEN_HEIGHT)
#error "The platform's build sets DOOM_MAX_SCREEN_WIDTH and DOOM_MAX_SCREEN_HEIGHT (its display)"
#endif
constexpr int MAXSCREENWIDTH = DOOM_MAX_SCREEN_WIDTH;
// The frame's width now (I_ApplyVideoOptions: a game's ORIGWIDTH,
// WIDESCREENWIDTH or the display's; the launcher's the display's). The
// classic screen's until the first frame is made.
inline int SCREENWIDTH = ORIGWIDTH;
// Its rows in memory: SCREENPITCH bytes apart, SCREENWIDTH of each shown
// (the rest unused). The software renderer draws a wall a column at a time,
// a byte a row, and the next column writes the same cache lines: the PSP's
// data cache (16 KiB, 64-byte lines, 128 sets of two) keeps a column's
// rows only when a row is a whole odd number of lines. 320 is five; WIDE's
// 432 put them on half the sets, four to a set of two, and its view drew in
// 2.5 times 4:3's time. So 432 is 448 apart (seven lines). The PSP's 480 is
// seven and a half: a row's line two rows on is fifteen lines on, so 256
// rows go round the sets twice, two to a set (as many as it keeps).
constexpr int ScreenPitchFor(int width)
{
    if (width % 64 == 32 && (width / 32) % 2 == 1)
        return width;
    const int lines = (width + 63) / 64;
    return width % 64 == 0 && lines % 2 == 1 ? width : (lines | 1) * 64;
}
constexpr int MAXSCREENPITCH = ScreenPitchFor(MAXSCREENWIDTH);
static_assert(ScreenPitchFor(ORIGWIDTH) == ORIGWIDTH && ScreenPitchFor(WIDESCREENWIDTH) == 448 &&
              ScreenPitchFor(480) == 480 && MAXSCREENPITCH >= MAXSCREENWIDTH);
inline int SCREENPITCH = ScreenPitchFor(ORIGWIDTH);
// Where the classic screen's column 0 is in the frame.
inline int WIDESCREENDELTA = 0;
// The classic screen's height, and the frame's now (ORIGHEIGHT, or the
// display's).
constexpr int ORIGHEIGHT = 200;
constexpr int MAXSCREENHEIGHT = DOOM_MAX_SCREEN_HEIGHT;
static_assert(MAXSCREENWIDTH >= WIDESCREENWIDTH && MAXSCREENHEIGHT >= ORIGHEIGHT);
inline int SCREENHEIGHT = ORIGHEIGHT;
// The software view drawn at a multiple of the frame's size, in a buffer of
// its own shown under the frame (a backend's view layer: a square frame a
// whole fraction of the display's size, the 2D in the frame). 1: the view in
// the frame itself. The most a platform's
// build allows: DOOM_MAX_VIEW_SCALE (the renderer's tables are that big).
#ifndef DOOM_MAX_VIEW_SCALE
#define DOOM_MAX_VIEW_SCALE 1
#endif
constexpr int MAXVIEWSCALE = DOOM_MAX_VIEW_SCALE;
constexpr int MAXVIEWWIDTH = MAXSCREENWIDTH * MAXVIEWSCALE;
constexpr int MAXVIEWHEIGHT = MAXSCREENHEIGHT * MAXVIEWSCALE;
inline int VIEWSCALE = 1;
// Where the classic screen's row 0 is in the frame (NATIVE: the 2D in the
// middle, as WIDESCREENDELTA puts it across).
inline int TALLSCREENDELTA = 0;
// The frame is shown a pixel to the display's (NATIVE): square. Doom's are
// 1.2 times as tall (320x200 shown at 4:3), so the view's rows are scaled
// by that (RenderView::yprojection).
inline bool SQUAREPIXELS = false;


// The maximum number of players, multiplayer/networking.
constexpr auto MAXPLAYERS = 4;

// State updates, number of tics / second.
constexpr auto TICRATE = 35;

// The current state of the game: whether we are
// playing, gazing at the intermission screen,
// the game final animation, or a demo.
enum gamestate_t
{
    GS_LEVEL,
    GS_INTERMISSION,
    GS_FINALE,
    GS_DEMOSCREEN
};

//
// Difficulty/skill settings/filters.
//

// Skill flags.
constexpr auto MTF_EASY = 1;
constexpr auto MTF_NORMAL = 2;
constexpr auto MTF_HARD = 4;

// Deaf monsters/do not react to sound.
constexpr auto MTF_AMBUSH = 8;

enum skill_t
{
    sk_baby,
    sk_easy,
    sk_medium,
    sk_hard,
    sk_nightmare
};


//
// Key cards.
//
enum card_t
{
    it_bluecard,
    it_yellowcard,
    it_redcard,
    it_blueskull,
    it_yellowskull,
    it_redskull,

    NUMCARDS
};


// The defined weapons,
//  including a marker indicating
//  user has not changed weapon.
enum weapontype_t
{
    wp_fist,
    wp_pistol,
    wp_shotgun,
    wp_chaingun,
    wp_missile,
    wp_plasma,
    wp_bfg,
    wp_chainsaw,
    wp_supershotgun,

    NUMWEAPONS,

    // No pending weapon change.
    wp_nochange
};


// Ammunition types defined.
enum ammotype_t
{
    am_clip,  // Pistol / chaingun ammo.
    am_shell, // Shotgun / double barreled shotgun.
    am_cell,  // Plasma rifle, BFG.
    am_misl,  // Missile launcher.
    NUMAMMO,
    am_noammo // Unlimited for chainsaw / fist.
};


// Power up artifacts.
enum powertype_t
{
    pw_invulnerability,
    pw_strength,
    pw_invisibility,
    pw_ironfeet,
    pw_allmap,
    pw_infrared,
    NUMPOWERS
};


//
// Power up durations,
//  how many seconds till expiration,
//  assuming TICRATE is 35 ticks/second.
//
enum powerduration_t
{
    INVULNTICS = (30 * TICRATE),
    INVISTICS = (60 * TICRATE),
    INFRATICS = (120 * TICRATE),
    IRONTICS = (60 * TICRATE)
};


//
// DOOM keyboard definition.
// This is the stuff configured by Setup.Exe.
// Most key data are simple ascii (uppercased).
//
constexpr auto KEY_RIGHTARROW = 0xae;
constexpr auto KEY_LEFTARROW = 0xac;
constexpr auto KEY_UPARROW = 0xad;
constexpr auto KEY_DOWNARROW = 0xaf;
constexpr auto KEY_ESCAPE = 27;
constexpr auto KEY_ENTER = 13;
constexpr auto KEY_TAB = 9;
constexpr auto KEY_F1 = (0x80 + 0x3b);
constexpr auto KEY_F2 = (0x80 + 0x3c);
constexpr auto KEY_F3 = (0x80 + 0x3d);
constexpr auto KEY_F4 = (0x80 + 0x3e);
constexpr auto KEY_F5 = (0x80 + 0x3f);
constexpr auto KEY_F6 = (0x80 + 0x40);
constexpr auto KEY_F7 = (0x80 + 0x41);
constexpr auto KEY_F8 = (0x80 + 0x42);
constexpr auto KEY_F9 = (0x80 + 0x43);
constexpr auto KEY_F10 = (0x80 + 0x44);
constexpr auto KEY_F11 = (0x80 + 0x57);
constexpr auto KEY_F12 = (0x80 + 0x58);

constexpr auto KEY_BACKSPACE = 127;
constexpr auto KEY_PAUSE = 0xff;

constexpr auto KEY_EQUALS = 0x3d;
constexpr auto KEY_MINUS = 0x2d;

constexpr auto KEY_RSHIFT = (0x80 + 0x36);
constexpr auto KEY_RCTRL = (0x80 + 0x1d);
constexpr auto KEY_RALT = (0x80 + 0x38);

constexpr auto KEY_LALT = KEY_RALT;

// Virtual keys with no keyboard equivalent, produced by the pad mapper.
// They live in the unused 0xe0.. range below KEY_PAUSE.
constexpr auto KEY_WEAPNEXT = 0xe0;
constexpr auto KEY_WEAPPREV = 0xe1;
// In a network game, SELECT held: the quick chat list (hu_stuff).
constexpr auto KEY_QUICKCHAT = 0xe2;
// In the menus, L and R: the tab before, the tab after (m_settings_page).
constexpr auto KEY_TABPREV = 0xe3;
constexpr auto KEY_TABNEXT = 0xe4;
// Triangle there: back (m_menu makes it KEY_BACKSPACE), but the settings
// page's own.
constexpr auto KEY_MENUNORTH = 0xe5;
// KEY BINDINGS' WEAPON SELECT: its button held (sys/i_input: past a tap),
// KEY_WEAPSELECT is held, and its PREVIOUS and NEXT buttons (L and R unless
// changed) send KEY_WEAPPICKPREV and KEY_WEAPPICKNEXT (their own keys not),
// to choose; on release, the weapon
// chosen (g_game).
constexpr auto KEY_WEAPSELECT = 0xe6;
constexpr auto KEY_WEAPPICKPREV = 0xe7;
constexpr auto KEY_WEAPPICKNEXT = 0xe8;


// DOOM basic types (boolean),
//  and max/min values.
//#include "core/doomtype.h"

// Fixed point.
//#include "core/m_fixed.h"

// Endianess handling.
//#include "core/m_swap.h"


// Binary Angles, sine/cosine/atan lookups.
//#include "core/tables.h"

// Event type.
//#include "core/d_event.h"

// Game function, skills.
//#include "game/g_game.h"

// All external data is defined here.
//#include "core/doomdata.h"

// All important printed strings.
// Language selection (message strings).
//#include "core/dstrings.h"

// Player is a special actor.
//struct player_t;


//#include "core/d_items.h"
//#include "play/d_player.h"
//#include "play/p_mobj.h"
//#include "game/d_net.h"

// PLAY
//#include "play/p_tick.h"


// Header, generated by sound utility.
// The utility was written by Dave Taylor.
//#include "core/sounds.h"


// __DOOMDEF__

} // namespace engine
