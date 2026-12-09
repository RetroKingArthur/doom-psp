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
//	Items: key cards, artifacts, weapon, ammunition.
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/doomdef.h"

namespace engine {


// Weapon info: sprite frames, ammunition use.
struct weaponinfo_t
{
    ammotype_t ammo;
    int upstate;
    int downstate;
    int readystate;
    int atkstate;
    int flashstate;
    // MBF21: flags (WPF_*), and the ammo a shot takes when a patch gives
    // it (ammopershotSet; otherwise the original games' amounts).
    int flags;
    int ammopershot;
    bool ammopershotSet;
};

// MBF21 weapon flags.
constexpr int WPF_NOTHRUST = 0x001;
constexpr int WPF_SILENT = 0x002;
constexpr int WPF_NOAUTOFIRE = 0x004;
constexpr int WPF_FLEEMELEE = 0x008;
constexpr int WPF_AUTOSWITCHFROM = 0x010;
constexpr int WPF_NOAUTOSWITCHTO = 0x020;

extern const weaponinfo_t* const weaponinfo; // NUMWEAPONS entries

} // namespace engine
