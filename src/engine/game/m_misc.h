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
//
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/doomtype.h"

#include <string>
#include <vector>

namespace engine {

//
// MISC
//


boolean M_WriteFile(char const* name, const void* source, int length);


int M_ReadFile(char const* name, byte** buffer);

void M_ScreenShot();

// True for paths that must not be prefixed with a directory: PSP device
// paths ("ms0:/...", "host0:/...") and host absolute paths ("/...").
inline bool M_IsAbsolutePath(const char* path)
{
    if (path[0] == '/' || path[0] == '\\')
        return true;
    for (const char* p = path; *p && *p != '/'; ++p)
        if (*p == ':')
            return true;
    return false;
}
void M_ScreenShotTo(const char* filename);

void M_LoadDefaults();

void M_SaveDefaults();
// For the log (LOGGING): the settings changed since the last call, as
// "name old -> new"; the first call, those not at their defaults
// ("name value (default d)").
std::vector<std::string> M_SettingsChanges();
// The settings file M_LoadDefaults read (default.cfg, or -config's),
// whether it was there, and how many of the settings it lacked.
const std::string& M_DefaultsFile();
bool M_DefaultsFound();
int M_DefaultsMissing();
// A number setting's value (null: no such setting), its default, and every
// number setting's name (the validation checks each).
int* M_SettingLocation(const char* name);
int M_SettingDefault(const char* name);
std::vector<std::string> M_SettingNames();

} // namespace engine
