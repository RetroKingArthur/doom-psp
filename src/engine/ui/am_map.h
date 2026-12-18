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
//  AutoMap module.
//
//-----------------------------------------------------------------------------

#pragma once

#include "core/d_event.h"

namespace engine {

// Used by ST StatusBar stuff.
constexpr int AM_MSGHEADER = ('a' << 24) + ('m' << 16);
constexpr int AM_MSGENTERED = AM_MSGHEADER | ('e' << 8);
constexpr int AM_MSGEXITED = AM_MSGHEADER | ('x' << 8);


// Called by main loop.
boolean AM_Responder(event_t* ev);

// Called by main loop.
// Loads the automap's graphics (kept for the session: they are tiny, and
// so never read from disk in the middle of play).
void AM_Init();

void AM_Ticker();

// Called by main loop,
// called instead of view drawer if automap active.
void AM_Drawer();

// Called to force the automap to quit
// if the level is completed while it is up.
void AM_Stop();

// MINIMAP (the settings' minimap): the automap in a corner of the view,
// over it; nothing while it is off.
void AM_DrawMinimap();

// Whether the automap is up.
bool AM_Active();

// Takes the automap down without stopping it, as a new level, a new game
// and the finale do (vanilla clears the flag only).
void AM_Hide();

} // namespace engine
