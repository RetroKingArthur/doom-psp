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
//  Nil.
//
//-----------------------------------------------------------------------------


#pragma once

namespace engine {

//
// MISC
//
// The command line (with doomargs.txt and response files expanded),
// read-only; set by M_SetArgs at start-up.
extern const int& myargc;
extern char** const& myargv;

void M_SetArgs(int argc, char** argv);

// Returns the position of the given parameter
// in the arg list (0 if not found).
int M_CheckParm(const char* check);

// Parses a whole decimal integer; false if text is not one.
bool M_ParseInt(const char* text, int& value);

// Value of the integer argument following parameter `check`, or `fallback`
// if the parameter is absent, has no value or the value is not a number.
int M_ParmInt(const char* check, int fallback);

} // namespace engine
