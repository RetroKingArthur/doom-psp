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
//	Mission begin melt/wipe screen special effect.
//
//-----------------------------------------------------------------------------


#include "core/z_zone.h"
#include "core/per_game.h"
#include "sys/i_video.h"
#include "render/v_video.h"
#include "render/v_ui.h"
#include "core/m_random.h"

#include "core/doomdef.h"

#include "render/f_wipe.h"

namespace engine {


//
//                       SCREEN WIPE PACKAGE
//

// when zero, stop the wipe
static boolean go = false;

static byte* wipe_scr_start;
static byte* wipe_scr_end;
static byte* wipe_scr;


// The melt moves two-pixel columns as 16-bit units.
static short* pixelPairs(byte* screen)
{
    return reinterpret_cast<short*>(screen);
}

// (The screens' rows are SCREENPITCH bytes apart, `width` of them shown:
// in pairs, pitch apart; the columns made are packed, height each.)
static void wipe_shittyColMajorXform(short* array, int width, int height, int pitch)
{
    int x;
    int y;
    short* dest;

    dest = Z_NewArray<short>(width * height, PU_STATIC);

    for (y = 0; y < height; y++)
        for (x = 0; x < width; x++)
            dest[x * height + y] = array[y * pitch + x];

    memcpy(array, dest, width * height * 2);

    Z_Free(dest);
}

static int wipe_initColorXForm(int width, int height, int ticks)
{
    memcpy(wipe_scr, wipe_scr_start, SCREENPITCH * height);
    return 0;
}

static int wipe_doColorXForm(int width, int height, int ticks)
{
    boolean changed;
    byte* w;
    byte* e;
    int newval;

    changed = false;
    // (What is shown only: a row's `width`, not the rest of its pitch.)
    for (int row = 0; row < height; ++row) {
        w = wipe_scr + row * SCREENPITCH;
        e = wipe_scr_end + row * SCREENPITCH;
        while (w != wipe_scr + row * SCREENPITCH + width) {
            if (*w != *e) {
                if (*w > *e) {
                    newval = *w - ticks;
                    if (newval < *e)
                        *w = *e;
                    else
                        *w = newval;
                    changed = true;
                } else if (*w < *e) {
                    newval = *w + ticks;
                    if (newval > *e)
                        *w = *e;
                    else
                        *w = newval;
                    changed = true;
                }
            }
            w++;
            e++;
        }
    }

    return !changed;
}

static int wipe_exitColorXForm(int width, int height, int ticks)
{
    return 0;
}


static int* y;
// The melt's unit: the UI's whole-number scale of the frame (render/v_ui:
// 2 on the Vita's 960x544, 1 on the PSP's and Doom's own). Its columns
// are 2 units wide and fall 8 units a tic: the same melt, in the same time,
// on a bigger frame.
static int scale = 1;

static int wipe_initMelt(int width, int height, int ticks)
{
    int i, r;

    // copy start screen to main screen
    memcpy(wipe_scr, wipe_scr_start, SCREENPITCH * height);

    // makes this wipe faster (in theory)
    // to have stuff in column-major format
    wipe_shittyColMajorXform(pixelPairs(wipe_scr_start), width / 2, height, SCREENPITCH / 2);
    wipe_shittyColMajorXform(pixelPairs(wipe_scr_end), width / 2, height, SCREENPITCH / 2);

    // setup initial column positions
    // (y<0 => not ready to scroll yet)
    // (A unit's columns as one: each of `width / scale` made as Doom makes
    // them, then given to the pixel columns it covers.)
    scale = V_UiFor(width, height).scale;
    const int made = width / scale;
    y = Z_NewArray<int>(width, PU_STATIC);
    y[0] = -(M_Random() % 16);
    for (i = 1; i < made; i++) {
        r = (M_Random() % 3) - 1;
        y[i] = y[i - 1] + r;
        if (y[i] > 0)
            y[i] = 0;
        else if (y[i] == -16)
            y[i] = -15;
    }
    for (i = width - 1; i >= 0 && scale > 1; i--)
        y[i] = y[i / scale];

    return 0;
}

static int wipe_doMelt(int width, int height, int ticks)
{
    int i;
    int j;
    int dy;
    int idx;

    short* s;
    short* d;
    boolean done = true;

    width /= 2;
    const int pitch = SCREENPITCH / 2; // (wipe_scr's rows, in pairs)

    while (ticks--) {
        for (i = 0; i < width; i++) {
            if (y[i] < 0) {
                y[i]++;
                done = false;
            } else if (y[i] < height) {
                dy = (y[i] < 16 * scale) ? y[i] + scale : 8 * scale;
                if (y[i] + dy >= height)
                    dy = height - y[i];
                s = &pixelPairs(wipe_scr_end)[i * height + y[i]];
                d = &pixelPairs(wipe_scr)[y[i] * pitch + i];
                idx = 0;
                for (j = dy; j; j--) {
                    d[idx] = *(s++);
                    idx += pitch;
                }
                y[i] += dy;
                s = &pixelPairs(wipe_scr_start)[i * height];
                d = &pixelPairs(wipe_scr)[y[i] * pitch + i];
                idx = 0;
                for (j = height - y[i]; j; j--) {
                    d[idx] = *(s++);
                    idx += pitch;
                }
                done = false;
            }
        }
    }

    return done;
}

static int wipe_exitMelt(int width, int height, int ticks)
{
    Z_Free(y);
    return 0;
}

void wipe_RemapStartScreen(const byte* remap)
{
    for (int i = 0; i < SCREENPITCH * SCREENHEIGHT; ++i)
        wipe_scr_start[i] = remap[wipe_scr_start[i]];
}

int wipe_StartScreen(int x, int y, int width, int height)
{
    wipe_scr_start = screens[2];
    I_ReadScreen(wipe_scr_start);
    return 0;
}

int wipe_EndScreen(int x, int y, int width, int height)
{
    wipe_scr_end = screens[3];
    I_ReadScreen(wipe_scr_end);
    // restore start scr. (rows SCREENPITCH apart, as the frame's)
    for (int row = y; row < y + height; ++row)
        memcpy(screens[0] + row * SCREENPITCH + x, wipe_scr_start + row * SCREENPITCH + x,
               static_cast<std::size_t>(width));
    V_MarkRect(x, y, width, height);
    return 0;
}

int wipe_ScreenWipe(int wipeno, int x, int y, int width, int height, int ticks)
{
    int rc;
    static int (*wipes[])(int, int, int) = {wipe_initColorXForm, wipe_doColorXForm,
                                            wipe_exitColorXForm, wipe_initMelt,
                                            wipe_doMelt,         wipe_exitMelt};


    // initial stuff
    if (!go) {
        go = true;
        // wipe_scr = Z_NewArray<byte>(width*height, PU_STATIC); // DEBUG
        wipe_scr = screens[0];
        (*wipes[wipeno * 3])(width, height, ticks);
    }

    // do a piece of wipe-in
    V_MarkRect(0, 0, width, height);
    rc = (*wipes[wipeno * 3 + 1])(width, height, ticks);
    //  V_DrawBlock(x, y, 0, width, height, wipe_scr); // DEBUG

    // final stuff
    if (rc) {
        go = false;
        (*wipes[wipeno * 3 + 2])(width, height, ticks);
    }

    return !go;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(wipe_scr_end, wipe_scr_start, y, scale, go, wipe_scr);

} // namespace engine
