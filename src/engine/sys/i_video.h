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
//	System specific interface stuff.
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/doomtype.h"

namespace engine {


// Called by D_DoomMain, determines the hardware configuration
// and sets up the video mode.
void I_InitGraphics();
// Whether I_InitGraphics has run (frames can be shown).
bool I_GraphicsUp();
void I_ShutdownGraphics();

// Takes full 8 bit values (768 bytes, RGB).
void I_SetPalette(const byte* palette);
// The palette I_SetPalette last showed (before gamma; nullptr: none yet).
const byte* I_ShownPalette();

void I_UpdateNoBlit();
void I_FinishUpdate();
void I_WaitVBL(int count);
void I_ReadScreen(byte* scr);


// Video options (persisted in the config file).
// Applies changes to the video_* settings below.
void I_ApplyVideoOptions();
// While a frame is drawn (D_Display): the settings read for it then (a
// SCREEN chosen as the view is drawn: the input read meanwhile, NetUpdate)
// apply when it ends, not under what is being drawn.
void I_HoldVideoOptions(bool hold);
struct I_VideoOptionsHeld
{
    I_VideoOptionsHeld() { I_HoldVideoOptions(true); }
    ~I_VideoOptionsHeld() { I_HoldVideoOptions(false); }
    I_VideoOptionsHeld(const I_VideoOptionsHeld&) = delete;
    I_VideoOptionsHeld& operator=(const I_VideoOptionsHeld&) = delete;
};
// A game's frames start (true: its loading done) or end (false: it is
// left): SCREEN NATIVE's frame is a game's only.
void I_SetGameFrame(bool game);
// The memory a game's frame takes (NATIVE's screens), taken before its zone
// is made: below it, and kept as games come and go.
void I_FitGameFrame();
// The frames from the next on: true, only the classic screen's part of
// NATIVE's frame, scaled to the display's height at 4:3 (the title,
// intermission and finale pictures, made for 320x200); false, the whole.
void I_ShowClassicPart(bool classic);


} // namespace engine
