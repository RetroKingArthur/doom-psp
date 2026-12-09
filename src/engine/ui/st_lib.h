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
// 	The status bar widget code.
//
//-----------------------------------------------------------------------------

#pragma once
// We are referring to patches.
#include "render/r_defs.h"

namespace engine {


//
// Background and foreground screen numbers
//
constexpr int ST_BG = 4;
constexpr int ST_FG = 0;


//
// Typedefs of widgets
//

// Number widget

struct st_number_t
{
    // upper right-hand corner
    //  of the number (right-justified)
    int x;
    int y;

    // max # of digits in number
    int width;

    // last number value
    int oldnum;

    // pointer to current value
    int* num;

    // pointer to boolean stating
    //  whether to update number
    boolean* on;

    // list of patches for 0-9
    patch_t** p;

    // user data
    int data;
};


// Percent widget ("child" of number widget,
//  or, more precisely, contains a number widget.)
struct st_percent_t
{
    // number information
    st_number_t n;

    // percent sign graphic
    patch_t* p;
};


// Multiple Icon widget
struct st_multicon_t
{
    // center-justified location of icons
    int x;
    int y;

    // last icon number
    int oldinum;

    // pointer to current icon
    int* inum;

    // pointer to boolean stating
    //  whether to update icon
    boolean* on;

    // list of icons
    patch_t** p;

    // user data
    int data;
};


// Binary Icon widget

struct st_binicon_t
{
    // center-justified location of icon
    int x;
    int y;

    // last icon value
    int oldval;

    // pointer to current icon status
    boolean* val;

    // pointer to boolean
    //  stating whether to update icon
    boolean* on;


    patch_t* p; // icon
    int data;   // user data
};


//
// Widget creation, access, and update routines
//

// Initializes widget library.
// More precisely, initialize STMINUS,
//  everything else is done somewhere else.
//
void STlib_init();


// Number widget routines
void STlib_initNum(st_number_t* n, int x, int y, patch_t** pl, int* num, boolean* on, int width);

void STlib_updateNum(st_number_t* n, boolean refresh);


// Percent widget routines
void STlib_initPercent(st_percent_t* p, int x, int y, patch_t** pl, int* num, boolean* on,
                       patch_t* percent);


void STlib_updatePercent(st_percent_t* per, int refresh);


// Multiple Icon widget routines
void STlib_initMultIcon(st_multicon_t* mi, int x, int y, patch_t** il, int* inum, boolean* on);


void STlib_updateMultIcon(st_multicon_t* mi, boolean refresh);

// Binary Icon widget routines

void STlib_initBinIcon(st_binicon_t* b, int x, int y, patch_t* i, boolean* val, boolean* on);

void STlib_updateBinIcon(st_binicon_t* bi, boolean refresh);

} // namespace engine
