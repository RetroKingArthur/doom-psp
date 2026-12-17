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
//   Menu widget stuff, episode selection and such.
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/d_event.h"

namespace engine {


//
// MENUS
//
// Called by main loop,
// saves config file and calls I_Quit when user exits.
// Even when the menu is not displayed,
// this can resize the view and change game parameters.
// Does all the real work of the menu interaction.
boolean M_Responder(event_t* ev);


// Called by main loop,
// only used for menu (skull cursor) animation.
void M_Ticker();

// Called by main loop,
// draws the menus directly into the screen buffer.
// (melting: again, on top of a screen wipe.)
void M_Drawer(bool melting = false);

// Changes whenever what M_Drawer() shows may change other than through
// input events (the skull cursor's animation) (for D_Display).
int M_DisplayKey();

// Called by D_DoomMain,
// loads the config file.
void M_Init();

// Text in Doom's small font (the HUD's), buttons named by V_ButtonChar
// drawn as pictures, at the classic 320x200 screen's coordinates; scale 2
// twice as large. Its width in pixels.
void M_WriteText(int x, int y, const char* string, int scale = 1);
int M_StringWidth(const char* string, int scale = 1);

// Called by intro code to force menu up upon a keypress,
// does nothing if menu is already up.
void M_StartControlPanel();

// Whether a menu (or a menu message) is up.
bool M_MenuActive();
// Whether the settings page is on the screen (up, and not hidden).
bool M_SettingsPageShown();

// Highlighted menu item (label or graphic name; on the settings page, the
// row chosen), "" if no menu is open.
const char* M_SelectedItem();

// The settings page's GAME: the messages on or off; to the title screen,
// once confirmed.
void M_ToggleMessages();
void M_EndGame();
// The menus closed (a new game started from the page).
void M_LeaveMenus();

} // namespace engine
