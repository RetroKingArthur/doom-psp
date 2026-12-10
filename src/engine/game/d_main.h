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
//	System specific interface stuff.
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/d_event.h"

#include <cstdint>
#include <string>

namespace engine {


constexpr auto MAXWADFILES = 20;


//
// D_DoomMain()
// Not a globally visible function, just included for source reference,
// calls all startup code, parses command line options.
// If not overrided by user input, calls N_AdvanceDemo.
//
void D_DoomMain();

// One option of the arguments file a first start writes (doomargs.txt):
// "# option", then what it does from the 32nd column (on the next line
// when the option is longer), and a newline.
std::string D_ArgsOption(const std::string& option, const char* does);

// What the game loaded (its WADs and patches) as one number: consoles play
// together only when theirs match (D_FilesFingerprint).
std::uint32_t D_GameFingerprint();
// The game played, for the others: D_GameTitle and -file's WADs.
std::string D_NetworkTitle();

// Called by IO functions when input is detected.
void D_PostEvent(event_t* ev);

// Takes the oldest pending event; false when there is none.
bool D_PopEvent(event_t& ev);


//
// BASE LEVEL
//
void D_PageTicker();

void D_AdvanceDemo();
// Runs a pending D_AdvanceDemo now (normally done at the next tic).
void D_DoAdvanceDemo();
void D_StartTitle();

extern const boolean& advancedemo; // D_AdvanceDemo was called

} // namespace engine
