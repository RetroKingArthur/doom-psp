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
//
// $Log:$
//
// DESCRIPTION:
//	DOOM strings, by language.
//
//-----------------------------------------------------------------------------


#pragma once
// All important printed strings.
// Language selection (message strings).
// Use -DFRENCH etc.

#ifdef FRENCH
#include "core/d_french.h"
#else
#include "core/d_englsh.h"

namespace engine {

#endif

// Misc. other strings.


//
// File locations,
//  relative to current position.
// Path names are OS-sensitive.
//


// Not done in french?

// QuitDOOM messages: per game, entry 0 is the language-sensitive default.
constexpr int NUM_QUITMESSAGES = 8;

extern const char* const doom1_endmsg[NUM_QUITMESSAGES];
extern const char* const doom2_endmsg[NUM_QUITMESSAGES];

} // namespace engine
