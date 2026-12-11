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
//	Mission start screen wipe/melt, special effects.
//
//-----------------------------------------------------------------------------


#pragma once

namespace engine {

//
//                       SCREEN WIPE PACKAGE
//

enum
{
    // simple gradual pixel change for 8-bit only
    wipe_ColorXForm,

    // weird screen melt
    wipe_Melt,

    wipe_NUMWIPES
};

int wipe_StartScreen(int x, int y, int width, int height);
// Passes the captured start screen through a colour remap table (the
// hardware renderer's: see ViewRenderer::wipeRemap).
void wipe_RemapStartScreen(const byte* remap);


int wipe_EndScreen(int x, int y, int width, int height);


int wipe_ScreenWipe(int wipeno, int x, int y, int width, int height, int ticks);

} // namespace engine
