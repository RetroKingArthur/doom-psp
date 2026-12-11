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
//
//-----------------------------------------------------------------------------

#include "core/m_argv.h"
#include "core/per_game.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace engine {


namespace {
int g_argc;
char** g_argv;
} // namespace

const int& myargc = g_argc;
char** const& myargv = g_argv;

void M_SetArgs(int argc, char** argv)
{
    g_argc = argc;
    g_argv = argv;
}


//
// M_CheckParm
// Checks for the given parameter
// in the program's command line arguments.
// Returns the argument number (1 to argc-1)
// or 0 if not present
int M_CheckParm(const char* check)
{
    int i;

    for (i = 1; i < myargc; i++) {
        if (!strcasecmp(check, myargv[i]))
            return i;
    }

    return 0;
}

bool M_ParseInt(const char* text, int& value)
{
    if (!text || !*text)
        return false;
    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(text, &end, 10);
    if (*end != '\0' || errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX)
        return false;
    value = static_cast<int>(parsed);
    return true;
}

int M_ParmInt(const char* check, int fallback)
{
    const int p = M_CheckParm(check);
    int value = 0;
    if (p && p < myargc - 1 && M_ParseInt(myargv[p + 1], value))
        return value;
    return fallback;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_argc, g_argv);

} // namespace engine
