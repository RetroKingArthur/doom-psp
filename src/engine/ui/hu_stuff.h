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
// DESCRIPTION:  Head up display
//
//-----------------------------------------------------------------------------

#pragma once
#include "core/d_event.h"
#include "render/r_defs.h"

namespace engine {


//
// Globally visible constants.
//
constexpr int HU_FONTSTART = '!'; // the first font characters
constexpr int HU_FONTEND = '_';   // the last font characters

// Calculate # of glyphs in font.
constexpr auto HU_FONTSIZE = (HU_FONTEND - HU_FONTSTART + 1);

constexpr auto HU_BROADCAST = 5;

constexpr auto HU_MSGREFRESH = KEY_ENTER;
constexpr auto HU_MSGX = 0;
constexpr auto HU_MSGY = 0;
constexpr auto HU_MSGWIDTH = 64; // in characters
constexpr auto HU_MSGHEIGHT = 1; // in lines

constexpr auto HU_MSGTIMEOUT = (4 * TICRATE);

//
// HEADS UP TEXT
//

void HU_Init();
void HU_Start();

boolean HU_Responder(event_t* ev);

void HU_Ticker();
void HU_Drawer();

// Sends chat macro `index` (0-9) to everyone, as typed chat goes (the quick
// chat's choice).
void HU_SendChatMacro(int index);
char HU_dequeueChatChar();
void HU_Erase();

// A level's title as the automap shows it ("E1M1: Hangar"; UMAPINFO's).
const char* HU_LevelTitle(int episode, int map);

// Changes whenever what HU_Drawer() shows may change (for D_Display).
unsigned HU_DisplayKey();

// The HUD font: character `index` counts from HU_FONTSTART.
patch_t* HU_FontChar(int index);

// Whether the chat line is being typed in.
bool HU_ChatOn();

// Shows the player's next message even when messages are off (the menu's
// "Messages OFF").
// The message shown, gone at once (a screenshot is about to be taken).
void HU_DropMessage();
void HU_ShowNextMessage();

// Frame rate and frame-time breakdown (top right).
struct PerfReport;
void HU_DrawPerf(const PerfReport& report);

extern const char* const player_names[];

} // namespace engine
