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
//
// $Log:$
//
// DESCRIPTION:  the automap code
//
//-----------------------------------------------------------------------------

#include <iterator>
#include <cstdio>


#include "platform/Platform.h"
#include "core/z_zone.h"
#include "core/per_game.h"
#include "game/g_demo.h"
#include "game/g_game.h"
#include "core/doomdef.h"
#include "ui/st_stuff.h"
#include "play/p_local.h"
#include "play/p_play.h"
#include "wad/w_wad.h"

#include "game/m_cheat.h"
#include "sys/i_system.h"

// Needs access to LFB.
#include "render/v_video.h"

// State.
#include "core/doomstat.h"
#include "render/r_state.h"

// Data.
#include "core/dstrings.h"

#include "ui/am_map.h"
#include "ui/hud_layout.h"
#include "game/g_session.h"
#include "game/m_settings.h"
#include "render/r_renderer.h"

#include <algorithm>
#include <cstdint>
#include <tuple>
#include <vector>

namespace engine {


// For use if I do walls with outsides/insides
constexpr auto REDS = (256 - 5 * 16);
constexpr auto REDRANGE = 16;
constexpr auto GREENS = (7 * 16);
constexpr auto GREENRANGE = 16;
constexpr auto GRAYS = (6 * 16);
constexpr auto GRAYSRANGE = 16;
constexpr auto BROWNS = (4 * 16);
constexpr auto YELLOWS = (256 - 32 + 7);
constexpr auto BLACK = 0;
constexpr auto WHITE = (256 - 47);

// Automap colors
constexpr auto BACKGROUND = BLACK;
constexpr auto WALLCOLORS = REDS;
constexpr auto WALLRANGE = REDRANGE;
constexpr auto TSWALLCOLORS = GRAYS;
constexpr auto FDWALLCOLORS = BROWNS;
constexpr auto CDWALLCOLORS = YELLOWS;
constexpr auto THINGCOLORS = GREENS;
constexpr auto THINGRANGE = GREENRANGE;
constexpr auto SECRETWALLCOLORS = WALLCOLORS;
constexpr auto GRIDCOLORS = (GRAYS + GRAYSRANGE / 2);
constexpr auto XHAIRCOLORS = GRAYS;

// drawing stuff
constexpr int FB = 0;

constexpr auto AM_PANDOWNKEY = KEY_DOWNARROW;
constexpr auto AM_PANUPKEY = KEY_UPARROW;
constexpr auto AM_PANRIGHTKEY = KEY_RIGHTARROW;
constexpr auto AM_PANLEFTKEY = KEY_LEFTARROW;
constexpr int AM_ZOOMINKEY = '=';
constexpr int AM_ZOOMOUTKEY = '-';
constexpr auto AM_STARTKEY = KEY_TAB;
constexpr auto AM_ENDKEY = KEY_TAB;
constexpr int AM_GOBIGKEY = '0';
constexpr int AM_FOLLOWKEY = 'f';
constexpr int AM_GRIDKEY = 'g';
constexpr int AM_MARKKEY = 'm';
constexpr int AM_CLEARMARKKEY = 'c';

constexpr auto AM_NUMMARKPOINTS = 10;

// scale on entry
constexpr auto INITSCALEMTOF = (.2 * FRACUNIT);
// how much the automap moves window per tic in frame-buffer coordinates
// moves 140 pixels in 1 second
constexpr auto F_PANINC = 4;
// how much zoom-in per tic
// goes to 2x in 1 second
constexpr auto M_ZOOMIN = ((int)(1.02 * FRACUNIT));
// how much zoom-out per tic
// pulls out to 0.5x in 1 second
constexpr auto M_ZOOMOUT = ((int)(FRACUNIT / 1.02));


// the following is crap
constexpr auto LINE_NEVERSEE = ML_DONTDRAW;

struct fpoint_t
{
    int x, y;
};

struct fline_t
{
    fpoint_t a, b;
};

struct mpoint_t
{
    fixed_t x, y;
};

struct mline_t
{
    mpoint_t a, b;
};

struct islope_t
{
    fixed_t slp, islp;
};


//
// The vector graphics for the automap.
//  A line drawing of the player pointing right,
//   starting from the middle.
//
constexpr fixed_t ARROWR = (8 * PLAYERRADIUS) / 7;
constexpr mline_t player_arrow[] = {
    {{-ARROWR + ARROWR / 8, 0}, {ARROWR, 0}},         // -----
    {{ARROWR, 0}, {ARROWR - ARROWR / 2, ARROWR / 4}}, // ----->
    {{ARROWR, 0}, {ARROWR - ARROWR / 2, -ARROWR / 4}},
    {{-ARROWR + ARROWR / 8, 0}, {-ARROWR - ARROWR / 8, ARROWR / 4}}, // >---->
    {{-ARROWR + ARROWR / 8, 0}, {-ARROWR - ARROWR / 8, -ARROWR / 4}},
    {{-ARROWR + 3 * ARROWR / 8, 0}, {-ARROWR + ARROWR / 8, ARROWR / 4}}, // >>--->
    {{-ARROWR + 3 * ARROWR / 8, 0}, {-ARROWR + ARROWR / 8, -ARROWR / 4}}};
constexpr int NUMPLYRLINES = static_cast<int>(std::size(player_arrow));

constexpr mline_t cheat_player_arrow[] = {
    {{-ARROWR + ARROWR / 8, 0}, {ARROWR, 0}},         // -----
    {{ARROWR, 0}, {ARROWR - ARROWR / 2, ARROWR / 6}}, // ----->
    {{ARROWR, 0}, {ARROWR - ARROWR / 2, -ARROWR / 6}},
    {{-ARROWR + ARROWR / 8, 0}, {-ARROWR - ARROWR / 8, ARROWR / 6}}, // >----->
    {{-ARROWR + ARROWR / 8, 0}, {-ARROWR - ARROWR / 8, -ARROWR / 6}},
    {{-ARROWR + 3 * ARROWR / 8, 0}, {-ARROWR + ARROWR / 8, ARROWR / 6}}, // >>----->
    {{-ARROWR + 3 * ARROWR / 8, 0}, {-ARROWR + ARROWR / 8, -ARROWR / 6}},
    {{-ARROWR / 2, 0}, {-ARROWR / 2, -ARROWR / 6}}, // >>-d--->
    {{-ARROWR / 2, -ARROWR / 6}, {-ARROWR / 2 + ARROWR / 6, -ARROWR / 6}},
    {{-ARROWR / 2 + ARROWR / 6, -ARROWR / 6}, {-ARROWR / 2 + ARROWR / 6, ARROWR / 4}},
    {{-ARROWR / 6, 0}, {-ARROWR / 6, -ARROWR / 6}}, // >>-dd-->
    {{-ARROWR / 6, -ARROWR / 6}, {0, -ARROWR / 6}},
    {{0, -ARROWR / 6}, {0, ARROWR / 4}},
    {{ARROWR / 6, ARROWR / 4}, {ARROWR / 6, -ARROWR / 7}}, // >>-ddt->
    {{ARROWR / 6, -ARROWR / 7}, {ARROWR / 6 + ARROWR / 32, -ARROWR / 7 - ARROWR / 32}},
    {{ARROWR / 6 + ARROWR / 32, -ARROWR / 7 - ARROWR / 32},
     {ARROWR / 6 + ARROWR / 10, -ARROWR / 7}}};
constexpr int NUMCHEATPLYRLINES = static_cast<int>(std::size(cheat_player_arrow));

constexpr mline_t thintriangle_guy[] = {
    {{static_cast<fixed_t>(-.5 * FRACUNIT), static_cast<fixed_t>(-.7 * FRACUNIT)}, {FRACUNIT, 0}},
    {{FRACUNIT, 0}, {static_cast<fixed_t>(-.5 * FRACUNIT), static_cast<fixed_t>(.7 * FRACUNIT)}},
    {{static_cast<fixed_t>(-.5 * FRACUNIT), static_cast<fixed_t>(.7 * FRACUNIT)},
     {static_cast<fixed_t>(-.5 * FRACUNIT), static_cast<fixed_t>(-.7 * FRACUNIT)}}};
constexpr int NUMTHINTRIANGLEGUYLINES = static_cast<int>(std::size(thintriangle_guy));


static int cheating = 0;
static int grid = 0;

static int leveljuststarted = 1; // kluge until AM_LevelInit() is called

static boolean automapactive = false;
static int finit_height = ORIGHEIGHT - 32;

// location of window on screen
static int f_x;
static int f_y;

// size of window on screen
static int f_w;
static int f_h;

static int lightlev; // used for funky strobing effect
static byte* fb;     // pseudo-frame buffer
static int amclock;

static mpoint_t m_paninc;    // how far the window pans each tic (map coords)
static fixed_t mtof_zoommul; // how far the window zooms in each tic (map coords)
static fixed_t ftom_zoommul; // how far the window zooms in each tic (fb coords)

static fixed_t m_x, m_y;   // LL x,y where the window is on the map (map coords)
static fixed_t m_x2, m_y2; // UR x,y where the window is on the map (map coords)

//
// width/height of window on map (map coords)
//
static fixed_t m_w;
static fixed_t m_h;

// based on level size
static fixed_t min_x;
static fixed_t min_y;
static fixed_t max_x;
static fixed_t max_y;

static fixed_t max_w; // max_x-min_x,
static fixed_t max_h; // max_y-min_y

// based on player size
static fixed_t min_w;
static fixed_t min_h;


static fixed_t min_scale_mtof; // used to tell when to stop zooming out
static fixed_t max_scale_mtof; // used to tell when to stop zooming in

// old stuff for recovery later
static fixed_t old_m_w, old_m_h;
static fixed_t old_m_x, old_m_y;

// old location used by the Follower routine
static mpoint_t f_oldloc;

// used by MTOF to scale from map-to-frame-buffer coords
static fixed_t scale_mtof = INITSCALEMTOF;
// used by FTOM to scale from frame-buffer-to-map coords (=1/scale_mtof)
static fixed_t scale_ftom;

// translates between frame-buffer and map distances
static inline fixed_t FTOM(int x)
{
    return FixedMul(x << 16, scale_ftom);
}
static inline int MTOF(fixed_t x)
{
    return FixedMul(x, scale_mtof) >> 16;
}
// translates between frame-buffer and map coordinates
static inline int CXMTOF(fixed_t x)
{
    return f_x + MTOF(x - m_x);
}
static inline int CYMTOF(fixed_t y)
{
    return f_y + (f_h - MTOF(y - m_y));
}

static player_t* plr; // the player represented by an arrow

static patch_t* marknums[10];                 // numbers used for marking by the automap
static mpoint_t markpoints[AM_NUMMARKPOINTS]; // where the points are
static int markpointnum = 0;                  // next point to be assigned

static int followplayer = 1; // specifies whether to follow the player around

static unsigned char cheat_amap_seq[] = {0xb2, 0x26, 0x26, 0x2e, 0xff};
static cheatseq_t cheat_amap = {cheat_amap_seq, nullptr};

static boolean stopped = true;

// The minimap (AM_DrawMinimap) being drawn: where its window is in the frame
// (f_x and f_y are 0, the window's own pixels), and a circle that clips it.
static int g_windowX = 0, g_windowY = 0;
static bool g_minimap = false;
static bool g_round = false;

// The round minimap's rows: of each row of a window `size` square, the
// columns [inLo, inHi) inside its circle (a pixel's centre (dx, dy) from
// the window's, in half pixels: dx * dx + dy * dy <= size * size), and
// [ringLo, ringHi) inside the circle 4 pixels in (its edge: inside the
// one, not the other). Worked out pixel by pixel, once a size: drawing
// then tests a pixel against its row's ends.
struct MinimapRows
{
    int size = -1;
    std::vector<int> inLo, inHi, ringLo, ringHi;
};
static MinimapRows g_rows;

static const MinimapRows& AM_minimapRows(int size)
{
    if (g_rows.size == size)
        return g_rows;
    g_rows.size = size;
    for (auto* v : {&g_rows.inLo, &g_rows.inHi, &g_rows.ringLo, &g_rows.ringHi})
        v->assign(static_cast<std::size_t>(size), 0);
    const int inner = (size - 4) * (size - 4);
    for (int j = 0; j < size; ++j) {
        int inLo = size, inHi = 0, ringLo = size, ringHi = 0;
        for (int i = 0; i < size; ++i) {
            const int dx = 2 * i + 1 - size, dy = 2 * j + 1 - size, d = dx * dx + dy * dy;
            if (d <= size * size) {
                inLo = std::min(inLo, i);
                inHi = i + 1;
            }
            if (d <= inner) {
                ringLo = std::min(ringLo, i);
                ringHi = i + 1;
            }
        }
        const auto row = static_cast<std::size_t>(j);
        g_rows.inLo[row] = inLo;
        g_rows.inHi[row] = std::max(inLo, inHi);
        g_rows.ringLo[row] = ringLo;
        g_rows.ringHi[row] = std::max(ringLo, ringHi);
    }
    return g_rows;
}
// Its arrow's scale: as large on it whatever its zoom.
static fixed_t g_arrowScale = FRACUNIT;

//extern byte screens[][SCREENWIDTH*SCREENHEIGHT];


//
//
//
static void AM_activateNewScale()
{
    m_x += m_w / 2;
    m_y += m_h / 2;
    m_w = FTOM(f_w);
    m_h = FTOM(f_h);
    m_x -= m_w / 2;
    m_y -= m_h / 2;
    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;
}

//
//
//
static void AM_saveScaleAndLoc()
{
    old_m_x = m_x;
    old_m_y = m_y;
    old_m_w = m_w;
    old_m_h = m_h;
}

//
//
//
static void AM_restoreScaleAndLoc()
{
    m_w = old_m_w;
    m_h = old_m_h;
    if (!followplayer) {
        m_x = old_m_x;
        m_y = old_m_y;
    } else {
        m_x = plr->mo->x - m_w / 2;
        m_y = plr->mo->y - m_h / 2;
    }
    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;

    // Change the scaling multipliers
    scale_mtof = FixedDiv(f_w << FRACBITS, m_w);
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
}

//
// adds a marker at the current location
//
static void AM_addMark()
{
    markpoints[markpointnum].x = m_x + m_w / 2;
    markpoints[markpointnum].y = m_y + m_h / 2;
    markpointnum = (markpointnum + 1) % AM_NUMMARKPOINTS;
}

//
// Determines bounding box of all vertices,
// sets global variables controlling zoom range.
//
static void AM_findMinMaxBoundaries()
{
    int i;
    fixed_t a;
    fixed_t b;

    min_x = min_y = MAXINT;
    max_x = max_y = -MAXINT;

    for (i = 0; i < P_Level().vertexes.size(); i++) {
        if (P_Level().vertexes[i].x < min_x)
            min_x = P_Level().vertexes[i].x;
        else if (P_Level().vertexes[i].x > max_x)
            max_x = P_Level().vertexes[i].x;

        if (P_Level().vertexes[i].y < min_y)
            min_y = P_Level().vertexes[i].y;
        else if (P_Level().vertexes[i].y > max_y)
            max_y = P_Level().vertexes[i].y;
    }

    max_w = max_x - min_x;
    max_h = max_y - min_y;

    min_w = 2 * PLAYERRADIUS; // const? never changed?
    min_h = 2 * PLAYERRADIUS;

    a = FixedDiv(f_w << FRACBITS, max_w);
    b = FixedDiv(f_h << FRACBITS, max_h);

    min_scale_mtof = a < b ? a : b;
    max_scale_mtof = FixedDiv(f_h << FRACBITS, 2 * PLAYERRADIUS);
}


//
//
//
static void AM_changeWindowLoc()
{
    if (m_paninc.x || m_paninc.y) {
        followplayer = 0;
        f_oldloc.x = MAXINT;
    }

    m_x += m_paninc.x;
    m_y += m_paninc.y;

    if (m_x + m_w / 2 > max_x)
        m_x = max_x - m_w / 2;
    else if (m_x + m_w / 2 < min_x)
        m_x = min_x - m_w / 2;

    if (m_y + m_h / 2 > max_y)
        m_y = max_y - m_h / 2;
    else if (m_y + m_h / 2 < min_y)
        m_y = min_y - m_h / 2;

    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;
}


//
//
//
static void AM_initVariables()
{
    int pnum;
    static event_t st_notify = {ev_keyup, AM_MSGENTERED};

    automapactive = true;
    fb = screens[0];

    f_oldloc.x = MAXINT;
    amclock = 0;
    lightlev = 0;

    m_paninc.x = m_paninc.y = 0;
    ftom_zoommul = FRACUNIT;
    mtof_zoommul = FRACUNIT;

    m_w = FTOM(f_w);
    m_h = FTOM(f_h);

    // find player to center on initially
    pnum = G_Session().consoleplayer;
    if (!G_Session().playeringame[pnum])
        for (pnum = 0; pnum < MAXPLAYERS; pnum++)
            if (G_Session().playeringame[pnum])
                break;

    plr = &players[pnum];
    m_x = plr->mo->x - m_w / 2;
    m_y = plr->mo->y - m_h / 2;
    AM_changeWindowLoc();

    // for saving & restoring
    old_m_x = m_x;
    old_m_y = m_y;
    old_m_w = m_w;
    old_m_h = m_h;

    // inform the status bar of the change
    ST_Responder(&st_notify);
}

//
//
//
void AM_Init()
{
    char namebuf[9];
    for (int i = 0; i < 10; i++) {
        snprintf(namebuf, sizeof(namebuf), "AMMNUM%d", i);
        marknums[i] = W_CacheLumpNameAs<patch_t>(namebuf, PU_STATIC);
    }
}

static void AM_clearMarks()
{
    int i;

    for (i = 0; i < AM_NUMMARKPOINTS; i++)
        markpoints[i].x = -1; // means empty
    markpointnum = 0;
}

//
// should be called at the start of every level
// right now, i figure it out myself
//
static void AM_LevelInit()
{
    leveljuststarted = 0;

    f_x = f_y = 0;
    f_w = SCREENWIDTH;
    f_h = finit_height + (SCREENHEIGHT - ORIGHEIGHT);

    AM_clearMarks();

    AM_findMinMaxBoundaries();
    scale_mtof = FixedDiv(min_scale_mtof, (int)(0.7 * FRACUNIT));
    if (scale_mtof > max_scale_mtof)
        scale_mtof = min_scale_mtof;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
}


//
//
//
bool AM_Active()
{
    return automapactive;
}

void AM_Hide()
{
    automapactive = false;
}

void AM_Stop()
{
    // (The original initialiser was shifted by one field, so the status bar
    //  never saw this notification.)
    static event_t st_notify = {ev_keyup, AM_MSGEXITED, 0, 0};

    automapactive = false;
    ST_Responder(&st_notify);
    stopped = true;
}

//
//
//
static void AM_Start()
{
    static int lastlevel = -1, lastepisode = -1;
    PER_GAME(lastlevel, lastepisode);

    if (!stopped)
        AM_Stop();
    stopped = false;
    if (lastlevel != G_Session().gamemap || lastepisode != G_Session().gameepisode) {
        AM_LevelInit();
        lastlevel = G_Session().gamemap;
        lastepisode = G_Session().gameepisode;
    }
    AM_initVariables();
}

//
// set the window scale to the maximum size
//
static void AM_minOutWindowScale()
{
    scale_mtof = min_scale_mtof;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    AM_activateNewScale();
}

//
// set the window scale to the minimum size
//
static void AM_maxOutWindowScale()
{
    scale_mtof = max_scale_mtof;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    AM_activateNewScale();
}


//
// Handle events (user inputs) in automap mode
//
boolean AM_Responder(event_t* ev)
{
    int rc;
    static int cheatstate = 0;
    static int bigstate = 0;
    static char buffer[20];
    PER_GAME(cheatstate, bigstate, buffer);

    rc = false;

    if (!automapactive) {
        if (ev->type == ev_keydown && ev->data1 == AM_STARTKEY) {
            AM_Start();
            G_EditSession().viewactive = false;
            rc = true;
        }
    }

    else if (ev->type == ev_keydown) {
        rc = true;
        switch (ev->data1) {
        case AM_PANRIGHTKEY: // pan right
            if (!followplayer)
                m_paninc.x = FTOM(F_PANINC);
            else
                rc = false;
            break;
        case AM_PANLEFTKEY: // pan left
            if (!followplayer)
                m_paninc.x = -FTOM(F_PANINC);
            else
                rc = false;
            break;
        case AM_PANUPKEY: // pan up
            if (!followplayer)
                m_paninc.y = FTOM(F_PANINC);
            else
                rc = false;
            break;
        case AM_PANDOWNKEY: // pan down
            if (!followplayer)
                m_paninc.y = -FTOM(F_PANINC);
            else
                rc = false;
            break;
        case AM_ZOOMOUTKEY: // zoom out
            mtof_zoommul = M_ZOOMOUT;
            ftom_zoommul = M_ZOOMIN;
            break;
        case AM_ZOOMINKEY: // zoom in
            mtof_zoommul = M_ZOOMIN;
            ftom_zoommul = M_ZOOMOUT;
            break;
        case AM_ENDKEY:
            bigstate = 0;
            G_EditSession().viewactive = true;
            AM_Stop();
            break;
        case AM_GOBIGKEY:
            bigstate = !bigstate;
            if (bigstate) {
                AM_saveScaleAndLoc();
                AM_minOutWindowScale();
            } else
                AM_restoreScaleAndLoc();
            break;
        case AM_FOLLOWKEY:
            followplayer = !followplayer;
            f_oldloc.x = MAXINT;
            plr->message = followplayer ? AMSTR_FOLLOWON : AMSTR_FOLLOWOFF;
            break;
        case AM_GRIDKEY:
            grid = !grid;
            plr->message = grid ? AMSTR_GRIDON : AMSTR_GRIDOFF;
            break;
        case AM_MARKKEY:
            snprintf(buffer, sizeof(buffer), "%s %d", AMSTR_MARKEDSPOT, markpointnum);
            plr->message = buffer;
            AM_addMark();
            break;
        case AM_CLEARMARKKEY:
            AM_clearMarks();
            plr->message = AMSTR_MARKSCLEARED;
            break;
        default:
            cheatstate = 0;
            rc = false;
        }
        if (!G_Session().deathmatch && cht_CheckCheat(&cheat_amap, ev->data1)) {
            G_MarkCheated();
            rc = false;
            cheating = (cheating + 1) % 3;
        }
    }

    else if (ev->type == ev_keyup) {
        rc = false;
        switch (ev->data1) {
        case AM_PANRIGHTKEY:
            if (!followplayer)
                m_paninc.x = 0;
            break;
        case AM_PANLEFTKEY:
            if (!followplayer)
                m_paninc.x = 0;
            break;
        case AM_PANUPKEY:
            if (!followplayer)
                m_paninc.y = 0;
            break;
        case AM_PANDOWNKEY:
            if (!followplayer)
                m_paninc.y = 0;
            break;
        case AM_ZOOMOUTKEY:
        case AM_ZOOMINKEY:
            mtof_zoommul = FRACUNIT;
            ftom_zoommul = FRACUNIT;
            break;
        }
    }

    return rc;
}


//
// Zooming
//
static void AM_changeWindowScale()
{
    // Change the scaling multipliers
    scale_mtof = FixedMul(scale_mtof, mtof_zoommul);
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);

    if (scale_mtof < min_scale_mtof)
        AM_minOutWindowScale();
    else if (scale_mtof > max_scale_mtof)
        AM_maxOutWindowScale();
    else
        AM_activateNewScale();
}


//
//
//
static void AM_doFollowPlayer()
{
    if (f_oldloc.x != plr->mo->x || f_oldloc.y != plr->mo->y) {
        m_x = FTOM(MTOF(plr->mo->x)) - m_w / 2;
        m_y = FTOM(MTOF(plr->mo->y)) - m_h / 2;
        m_x2 = m_x + m_w;
        m_y2 = m_y + m_h;
        f_oldloc.x = plr->mo->x;
        f_oldloc.y = plr->mo->y;

        //  m_x = FTOM(MTOF(plr->mo->x - m_w/2));
        //  m_y = FTOM(MTOF(plr->mo->y - m_h/2));
        //  m_x = plr->mo->x - m_w/2;
        //  m_y = plr->mo->y - m_h/2;
    }
}

//
// Updates on Game Tick
//
void AM_Ticker()
{
    if (!automapactive)
        return;

    amclock++;

    if (followplayer)
        AM_doFollowPlayer();

    // Change the zoom if necessary
    if (ftom_zoommul != FRACUNIT)
        AM_changeWindowScale();

    // Change x,y location
    if (m_paninc.x || m_paninc.y)
        AM_changeWindowLoc();

    // Update light level
    // AM_updateLightLev();
}


//
// Clear automap frame buffer.
//
static void AM_clearFB(int color)
{
    memset(fb, color, SCREENPITCH * f_h); // (the full map's: f_w is the frame's)
}


//
// Automap clipping of lines.
//
// Based on Cohen-Sutherland clipping algorithm but with a slightly
// faster reject and precalculated slopes.  If the speed is needed,
// use a hash algorithm to handle  the common cases.
//
static boolean AM_clipMline(mline_t* ml, fline_t* fl)
{
    enum
    {
        LEFT = 1,
        RIGHT = 2,
        BOTTOM = 4,
        TOP = 8
    };

    int outcode1 = 0;
    int outcode2 = 0;
    int outside;

    fpoint_t tmp;
    int dx;
    int dy;


    auto outcode = [](int mx, int my) {
        int oc = 0;
        if (my < 0)
            oc |= TOP;
        else if (my >= f_h)
            oc |= BOTTOM;
        if (mx < 0)
            oc |= LEFT;
        else if (mx >= f_w)
            oc |= RIGHT;
        return oc;
    };


    // do trivial rejects and outcodes
    if (ml->a.y > m_y2)
        outcode1 = TOP;
    else if (ml->a.y < m_y)
        outcode1 = BOTTOM;

    if (ml->b.y > m_y2)
        outcode2 = TOP;
    else if (ml->b.y < m_y)
        outcode2 = BOTTOM;

    if (outcode1 & outcode2)
        return false; // trivially outside

    if (ml->a.x < m_x)
        outcode1 |= LEFT;
    else if (ml->a.x > m_x2)
        outcode1 |= RIGHT;

    if (ml->b.x < m_x)
        outcode2 |= LEFT;
    else if (ml->b.x > m_x2)
        outcode2 |= RIGHT;

    if (outcode1 & outcode2)
        return false; // trivially outside

    // transform to frame-buffer coordinates.
    fl->a.x = CXMTOF(ml->a.x);
    fl->a.y = CYMTOF(ml->a.y);
    fl->b.x = CXMTOF(ml->b.x);
    fl->b.y = CYMTOF(ml->b.y);

    outcode1 = outcode(fl->a.x, fl->a.y);
    outcode2 = outcode(fl->b.x, fl->b.y);

    if (outcode1 & outcode2)
        return false;

    while (outcode1 | outcode2) {
        // may be partially inside box
        // find an outside point
        if (outcode1)
            outside = outcode1;
        else
            outside = outcode2;

        // clip to each side
        if (outside & TOP) {
            dy = fl->a.y - fl->b.y;
            dx = fl->b.x - fl->a.x;
            tmp.x = fl->a.x + (dx * (fl->a.y)) / dy;
            tmp.y = 0;
        } else if (outside & BOTTOM) {
            dy = fl->a.y - fl->b.y;
            dx = fl->b.x - fl->a.x;
            tmp.x = fl->a.x + (dx * (fl->a.y - f_h)) / dy;
            tmp.y = f_h - 1;
        } else if (outside & RIGHT) {
            dy = fl->b.y - fl->a.y;
            dx = fl->b.x - fl->a.x;
            tmp.y = fl->a.y + (dy * (f_w - 1 - fl->a.x)) / dx;
            tmp.x = f_w - 1;
        } else if (outside & LEFT) {
            dy = fl->b.y - fl->a.y;
            dx = fl->b.x - fl->a.x;
            tmp.y = fl->a.y + (dy * (-fl->a.x)) / dx;
            tmp.x = 0;
        }

        if (outside == outcode1) {
            fl->a = tmp;
            outcode1 = outcode(fl->a.x, fl->a.y);
        } else {
            fl->b = tmp;
            outcode2 = outcode(fl->b.x, fl->b.y);
        }

        if (outcode1 & outcode2)
            return false; // trivially outside
    }

    return true;
}
#undef DOOUTCODE


//
// Classic Bresenham w/ whatever optimizations needed for speed
//
static void AM_drawFline(fline_t* fl, int color)
{
    int x;
    int y;
    int dx;
    int dy;
    int sx;
    int sy;
    int ax;
    int ay;
    int d;

    static int fuck = 0;

    // For debugging only
    if (fl->a.x < 0 || fl->a.x >= f_w || fl->a.y < 0 || fl->a.y >= f_h || fl->b.x < 0 ||
        fl->b.x >= f_w || fl->b.y < 0 || fl->b.y >= f_h) {
        I_Printf("fuck %d \r", fuck++);
        return;
    }

    // (Through what patches are drawn through: the hardware's view behind
    // keeps its index out of them. Once a line.)
    const byte shade = V_PatchRemap()[static_cast<byte>(color)];
    // (The round minimap: a pixel inside its circle, by its row's ends.)
    const MinimapRows* const round = g_round ? &AM_minimapRows(f_w) : nullptr;
    auto putdot = [shade, round](int x, int y, int) {
        if (round) {
            const auto row = static_cast<std::size_t>(y);
            if (x < round->inLo[row] || x >= round->inHi[row])
                return;
        }
        fb[(g_windowY + y) * SCREENPITCH + g_windowX + x] = shade;
    };

    dx = fl->b.x - fl->a.x;
    ax = 2 * (dx < 0 ? -dx : dx);
    sx = dx < 0 ? -1 : 1;

    dy = fl->b.y - fl->a.y;
    ay = 2 * (dy < 0 ? -dy : dy);
    sy = dy < 0 ? -1 : 1;

    x = fl->a.x;
    y = fl->a.y;

    if (ax > ay) {
        d = ay - ax / 2;
        while (true) {
            putdot(x, y, color);
            if (x == fl->b.x)
                return;
            if (d >= 0) {
                y += sy;
                d -= ax;
            }
            x += sx;
            d += ay;
        }
    } else {
        d = ax - ay / 2;
        while (true) {
            putdot(x, y, color);
            if (y == fl->b.y)
                return;
            if (d >= 0) {
                x += sx;
                d -= ay;
            }
            y += sy;
            d += ax;
        }
    }
}


//
// Clip lines, draw visible part sof lines.
//
static void AM_drawMline(mline_t* ml, int color)
{
    static fline_t fl;

    if (AM_clipMline(ml, &fl))
        AM_drawFline(&fl, color); // draws it on frame buffer using fb coords
}


//
// Draws flat (floor/ceiling tile) aligned grid lines.
//
static void AM_drawGrid(int color)
{
    fixed_t x, y;
    fixed_t start, end;
    mline_t ml;

    // Figure out start of vertical gridlines
    start = m_x;
    if ((start - P_Level().bmaporgx) % (MAPBLOCKUNITS << FRACBITS))
        start += (MAPBLOCKUNITS << FRACBITS) -
                 ((start - P_Level().bmaporgx) % (MAPBLOCKUNITS << FRACBITS));
    end = m_x + m_w;

    // draw vertical gridlines
    ml.a.y = m_y;
    ml.b.y = m_y + m_h;
    for (x = start; x < end; x += (MAPBLOCKUNITS << FRACBITS)) {
        ml.a.x = x;
        ml.b.x = x;
        AM_drawMline(&ml, color);
    }

    // Figure out start of horizontal gridlines
    start = m_y;
    if ((start - P_Level().bmaporgy) % (MAPBLOCKUNITS << FRACBITS))
        start += (MAPBLOCKUNITS << FRACBITS) -
                 ((start - P_Level().bmaporgy) % (MAPBLOCKUNITS << FRACBITS));
    end = m_y + m_h;

    // draw horizontal gridlines
    ml.a.x = m_x;
    ml.b.x = m_x + m_w;
    for (y = start; y < end; y += (MAPBLOCKUNITS << FRACBITS)) {
        ml.a.y = y;
        ml.b.y = y;
        AM_drawMline(&ml, color);
    }
}

// The lines the window may show, by the blockmap: each once, in the
// order of the map's list (drawn in that order, the same pixels as going
// through them all). A window over much of the map: all of them.
// (A bit per line marks them, read back in order: no sort of the
// thousands a large map's blocks list.)
static std::vector<std::uint32_t> g_lineBits;
static std::vector<int> g_nearLines;

static bool AM_listNearLines()
{
    const auto& lines = P_Level().lines;
    if (!blockmap || !blockmaplump || bmapwidth <= 0 || bmapheight <= 0)
        return false;
    auto block = [](fixed_t at, fixed_t origin, int count) {
        return std::clamp((at - origin) >> MAPBLOCKSHIFT, 0, count - 1);
    };
    const int x0 = block(m_x, P_Level().bmaporgx, bmapwidth);
    const int x1 = block(m_x2, P_Level().bmaporgx, bmapwidth);
    const int y0 = block(m_y, P_Level().bmaporgy, bmapheight);
    const int y1 = block(m_y2, P_Level().bmaporgy, bmapheight);
    if ((x1 - x0 + 1) * (y1 - y0 + 1) * 2 > bmapwidth * bmapheight)
        return false;
    const auto count = static_cast<std::size_t>(lines.size());
    g_lineBits.assign((count + 31) / 32, 0);
    for (int by = y0; by <= y1; ++by)
        for (int bx = x0; bx <= x1; ++bx)
            for (const int* list = blockmaplump + blockmap[by * bmapwidth + bx]; *list != -1;
                 ++list) {
                const auto i = static_cast<std::size_t>(*list);
                if (i < count)
                    g_lineBits[i >> 5] |= 1u << (i & 31);
            }
    g_nearLines.clear();
    for (std::size_t w = 0; w < g_lineBits.size(); ++w)
        for (std::uint32_t bits = g_lineBits[w]; bits; bits &= bits - 1)
            g_nearLines.push_back(static_cast<int>(w * 32 + __builtin_ctz(bits)));
    return true;
}

//
// Determines visible lines, draws them.
// This is LineDef based, not LineSeg based.
//
static void AM_drawWall(int index)
{
    const line_t& line = P_Level().lines[index];
    // (Its flags first: a line not seen is not drawn, and its ends are read
    // only for one that is, from the packed copy.)
    const bool mapped = cheating || (line.flags & ML_MAPPED);
    if (!mapped && !plr->powers[pw_allmap])
        return;
    if ((line.flags & LINE_NEVERSEE) && !cheating)
        return;
    fixed_t ends[4];
    P_LineEnds(index, ends);
    mline_t l;
    l.a.x = ends[0];
    l.a.y = ends[1];
    l.b.x = ends[2];
    l.b.y = ends[3];
    if (mapped) {
        if (!line.backsector) {
            AM_drawMline(&l, WALLCOLORS + lightlev);
        } else {
            if (line.special == 39) { // teleporters
                AM_drawMline(&l, WALLCOLORS + WALLRANGE / 2);
            } else if (line.flags & ML_SECRET) // secret door
            {
                if (cheating)
                    AM_drawMline(&l, SECRETWALLCOLORS + lightlev);
                else
                    AM_drawMline(&l, WALLCOLORS + lightlev);
            } else if (line.backsector->floorheight != line.frontsector->floorheight) {
                AM_drawMline(&l, FDWALLCOLORS + lightlev); // floor level change
            } else if (line.backsector->ceilingheight != line.frontsector->ceilingheight) {
                AM_drawMline(&l, CDWALLCOLORS + lightlev); // ceiling level change
            } else if (cheating) {
                AM_drawMline(&l, TSWALLCOLORS + lightlev);
            }
        }
    } else {
        AM_drawMline(&l, GRAYS + 3); // (the computer map)
    }
}

static void AM_drawWalls()
{
    const auto& lines = P_Level().lines;
    platform::setPhase(platform::Phase::MapNear); // (HW TEST SAMPLE's parts)
    const bool near = AM_listNearLines();
    platform::setPhase(platform::Phase::MapLines);
    if (near) {
        for (const int i : g_nearLines)
            AM_drawWall(i);
        platform::setPhase(platform::Phase::Minimap);
        return;
    }
    for (int i = 0; i < lines.size(); i++)
        AM_drawWall(i);
}


//
// Rotation in 2D.
// Used to rotate player arrow line character.
//
static void AM_rotate(fixed_t* x, fixed_t* y, angle_t a)
{
    fixed_t tmpx;

    tmpx = FixedMul(*x, finecosine[a >> ANGLETOFINESHIFT]) -
           FixedMul(*y, finesine[a >> ANGLETOFINESHIFT]);

    *y = FixedMul(*x, finesine[a >> ANGLETOFINESHIFT]) +
         FixedMul(*y, finecosine[a >> ANGLETOFINESHIFT]);

    *x = tmpx;
}

static void AM_drawLineCharacter(const mline_t* lineguy, int lineguylines, fixed_t scale,
                                 angle_t angle, int color, fixed_t x, fixed_t y)
{
    int i;
    mline_t l;

    for (i = 0; i < lineguylines; i++) {
        l.a.x = lineguy[i].a.x;
        l.a.y = lineguy[i].a.y;

        if (scale) {
            l.a.x = FixedMul(scale, l.a.x);
            l.a.y = FixedMul(scale, l.a.y);
        }

        if (angle)
            AM_rotate(&l.a.x, &l.a.y, angle);

        l.a.x += x;
        l.a.y += y;

        l.b.x = lineguy[i].b.x;
        l.b.y = lineguy[i].b.y;

        if (scale) {
            l.b.x = FixedMul(scale, l.b.x);
            l.b.y = FixedMul(scale, l.b.y);
        }

        if (angle)
            AM_rotate(&l.b.x, &l.b.y, angle);

        l.b.x += x;
        l.b.y += y;

        AM_drawMline(&l, color);
    }
}

static void AM_drawPlayers()
{
    int i;
    player_t* p;
    static int their_colors[] = {GREENS, GRAYS, BROWNS, REDS};
    int their_color = -1;
    int color;

    if (!G_Session().netgame) {
        // (The minimap: where the view is, between tics too.)
        const ViewState& view = R_View().view;
        const bool seen = g_minimap && view.player == plr;
        const fixed_t x = seen ? view.x : plr->mo->x, y = seen ? view.y : plr->mo->y;
        const angle_t angle = seen ? view.angle : plr->mo->angle;
        // (Larger on the minimap: at its scale the arrow would be a dot.)
        const fixed_t size = g_minimap ? g_arrowScale : 0;
        if (cheating)
            AM_drawLineCharacter(cheat_player_arrow, NUMCHEATPLYRLINES, size, angle, WHITE, x, y);
        else
            AM_drawLineCharacter(player_arrow, NUMPLYRLINES, size, angle, WHITE, x, y);
        return;
    }

    for (i = 0; i < MAXPLAYERS; i++) {
        their_color++;
        p = &players[i];

        if ((G_Session().deathmatch && !G_SingleDemo()) && p != plr)
            continue;

        if (!G_Session().playeringame[i])
            continue;

        if (p->powers[pw_invisibility])
            color = 246; // *close* to black
        else
            color = their_colors[their_color];

        AM_drawLineCharacter(player_arrow, NUMPLYRLINES, 0, p->mo->angle, color, p->mo->x,
                             p->mo->y);
    }
}

static void AM_drawThings(int colors, int colorrange)
{
    int i;
    mobj_t* t;

    for (i = 0; i < P_Level().sectors.size(); i++) {
        t = P_Level().sectors[i].thinglist;
        while (t) {
            AM_drawLineCharacter(thintriangle_guy, NUMTHINTRIANGLEGUYLINES, 16 << FRACBITS,
                                 t->angle, colors + lightlev, t->x, t->y);
            t = t->snext;
        }
    }
}

static void AM_drawMarks()
{
    int i, fx, fy, w, h;

    for (i = 0; i < AM_NUMMARKPOINTS; i++) {
        if (markpoints[i].x != -1) {
            //      w = SHORT(marknums[i]->width);
            //      h = SHORT(marknums[i]->height);
            w = 5; // because something's wrong with the wad, i guess
            h = 6; // because something's wrong with the wad, i guess
            fx = CXMTOF(markpoints[i].x);
            fy = CYMTOF(markpoints[i].y);
            if (fx >= f_x && fx <= f_w - w && fy >= f_y && fy <= f_h - h)
                V_DrawPatch(fx - WIDESCREENDELTA, fy - TALLSCREENDELTA, FB, marknums[i]);
        }
    }
}

static void AM_drawCrosshair(int color)
{
    // (Doom's pixel f_w * (f_h + 1) / 2 of rows f_w long: in rows SCREENPITCH
    // apart.)
    const int at = (f_w * (f_h + 1)) / 2;
    fb[at / f_w * SCREENPITCH + at % f_w] = color; // single point for now
}

void AM_Drawer()
{
    if (!automapactive)
        return;

    // The frame changed width (widescreen switched): the map fills it, its
    // centre where it was.
    if (f_w != SCREENWIDTH) {
        f_w = SCREENWIDTH;
        AM_findMinMaxBoundaries();
        AM_activateNewScale();
    }

    AM_clearFB(BACKGROUND);
    if (grid)
        AM_drawGrid(GRIDCOLORS);
    AM_drawWalls();
    AM_drawPlayers();
    if (cheating == 2)
        AM_drawThings(THINGCOLORS, THINGRANGE);
    AM_drawCrosshair(XHAIRCOLORS);

    AM_drawMarks();

    V_MarkRect(f_x, f_y, f_w, f_h);
}

void AM_DrawMinimap()
{
    const Settings& set = M_Settings();
    player_t* const player = &players[G_Session().displayplayer];
    if (set.minimap == kMinimapOff || !player->mo || P_Level().lines.size() == 0)
        return;
    // (Its corner from ui/hud_layout's places: under the message line.)
    const HudPlaces places = HUD_Places();
    const int margin = places.margin, top = places.underMessages;
    // ZOOM: the map units a pixel shows.
    const int units = kMinimapZooms[std::clamp(set.minimap_zoom, 0, 2)];
    const fixed_t scale = FRACUNIT / units;
    const int size = kMinimapSizes[std::clamp(set.minimap_size, 0, 2)];
    const bool circle = set.minimap_shape == kMinimapCircle;
    const int left = set.minimap == kMinimapLeft ? margin : places.width - margin - size;
    platform::setPhase(platform::Phase::MapDim); // (HW TEST SAMPLE's parts)
    // Dimmed under it: the square, or the circle's rows.
    const MinimapRows* const rows = circle ? &AM_minimapRows(size) : nullptr;
    R_DimRows(left, top, size, rows ? rows->inLo.data() : nullptr,
              rows ? rows->inHi.data() : nullptr);
    platform::setPhase(platform::Phase::Minimap);

    // The automap's window, kept: the minimap's in its place for the while.
    const auto kept = std::make_tuple(f_x, f_y, f_w, f_h, m_x, m_y, m_x2, m_y2, m_w, m_h,
                                      scale_mtof, scale_ftom, fb, plr, lightlev);
    f_x = f_y = 0;
    f_w = f_h = size;
    g_windowX = left;
    g_windowY = top;
    g_minimap = true;
    g_round = circle;
    g_arrowScale = units * FRACUNIT / 4;
    fb = screens[0];
    plr = player;
    lightlev = 0;
    scale_mtof = scale;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    m_w = FTOM(f_w);
    m_h = FTOM(f_h);
    m_x = R_View().view.x - m_w / 2;
    m_y = R_View().view.y - m_h / 2;
    m_x2 = m_x + m_w;
    m_y2 = m_y + m_h;

    AM_drawWalls();
    AM_drawPlayers();
    if (cheating == 2)
        AM_drawThings(THINGCOLORS, THINGRANGE);
    // The edge: a frame, or a ring.
    platform::setPhase(platform::Phase::MapDim);
    const auto edge = static_cast<byte>(V_PatchRemap()[GRAYS + 8]);
    for (int j = 0; j < size; ++j) {
        byte* const line = screens[0] + (top + j) * SCREENPITCH + left;
        if (!circle) {
            // A frame: the first and last rows whole, the sides between.
            if (j == 0 || j == size - 1) {
                std::fill_n(line, size, edge);
            } else {
                line[0] = edge;
                line[size - 1] = edge;
            }
            continue;
        }
        // A ring: inside the circle, not the one 4 pixels in.
        const auto row = static_cast<std::size_t>(j);
        for (int i = rows->inLo[row]; i < rows->inHi[row]; ++i)
            if (i < rows->ringLo[row] || i >= rows->ringHi[row])
                line[i] = edge;
    }
    V_MarkRect(left, top, size, size);

    g_windowX = g_windowY = 0;
    g_minimap = g_round = false;
    std::tie(f_x, f_y, f_w, f_h, m_x, m_y, m_x2, m_y2, m_w, m_h, scale_mtof, scale_ftom, fb, plr,
             lightlev) = kept;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_lineBits, g_nearLines, g_windowX, g_windowY, g_minimap, g_round, g_rows, g_arrowScale,
         leveljuststarted, finit_height, max_w, max_h, min_w, min_h, cheat_amap, markpoints,
         scale_ftom, scale_mtof, followplayer, ftom_zoommul, markpointnum, mtof_zoommul,
         automapactive, cheat_amap_seq, max_scale_mtof, min_scale_mtof, fb, f_h, f_w, f_x, f_y, m_h,
         m_w, m_x, m_y, plr, grid, m_x2, m_y2, max_x, max_y, min_x, min_y, amclock, old_m_h,
         old_m_w, old_m_x, old_m_y, stopped, cheating, f_oldloc, lightlev, m_paninc, marknums);

} // namespace engine
