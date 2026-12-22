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
// DESCRIPTION:  none
//
//-----------------------------------------------------------------------------

#pragma once
// We are referring to patches.
#include "render/r_defs.h"

namespace engine {


// background and foreground screen numbers
// different from other modules.
constexpr int HU_BG = 1;
constexpr int HU_FG = 0;

// font stuff
constexpr auto HU_CHARERASE = KEY_BACKSPACE;

constexpr auto HU_MAXLINES = 4;
constexpr auto HU_MAXLINELENGTH = 80;

//
// Typedefs of widgets
//

// Text Line widget
//  (parent of Scrolling Text and Input Text widgets)
struct hu_textline_t
{
    // left-justified position of scrolling text window
    int x;
    int y;

    patch_t** f;                  // font
    int sc;                       // start character
    char l[HU_MAXLINELENGTH + 1]; // line of text
    int len;                      // current line length

    // whether this line needs to be udpated
    int needsupdate;
};


// Scrolling Text window widget
//  (child of Text Line widget)
struct hu_stext_t
{
    hu_textline_t l[HU_MAXLINES]; // text lines to draw
    int h;                        // height in lines
    int cl;                       // current line number

    // pointer to boolean stating whether to update window
    boolean* on;
    boolean laston; // last value of *->on.
};


// Input Text Line widget
//  (child of Text Line widget)
struct hu_itext_t
{
    hu_textline_t l; // text line to input on

    // left margin past which I am not to delete characters
    int lm;

    // pointer to boolean stating whether to update window
    boolean* on;
    boolean laston; // last value of *->on;
};


//
// Widget creation, access, and update routines
//

// initializes heads-up widget library


//
// textline code
//

// clear a line of text


void HUlib_initTextLine(hu_textline_t* t, int x, int y, patch_t** f, int sc);

// returns success
boolean HUlib_addCharToTextLine(hu_textline_t* t, char ch);

// returns success


// draws tline
void HUlib_drawTextLine(hu_textline_t* l, boolean drawcursor);

// erases text line
void HUlib_eraseTextLine(hu_textline_t* l);


//
// Scrolling Text window widget routines
//

// ?
void HUlib_initSText(hu_stext_t* s, int x, int y, int h, patch_t** font, int startchar,
                     boolean* on);

// add a new line


// ?
void HUlib_addMessageToSText(hu_stext_t* s, const char* prefix, const char* msg);

// draws stext
void HUlib_drawSText(hu_stext_t* s);

// erases all stext lines
void HUlib_eraseSText(hu_stext_t* s);

// Input Text Line widget routines
void HUlib_initIText(hu_itext_t* it, int x, int y, patch_t** font, int startchar, boolean* on);

// enforces left margin


// enforces left margin


// resets line and left margin
void HUlib_resetIText(hu_itext_t* it);

// left of left-margin


// whether eaten
boolean HUlib_keyInIText(hu_itext_t* it, unsigned char ch);

void HUlib_drawIText(hu_itext_t* it);

// erases all itext lines
void HUlib_eraseIText(hu_itext_t* it);

} // namespace engine
