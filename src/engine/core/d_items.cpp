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

// We are referring to sprite numbers.
#include "core/deh_tables.h"
#include "core/per_game.h"
#include "core/info.h"

#include "core/d_items.h"

#include <initializer_list>

namespace engine {


//
// PSPRITE ACTIONS for waepons.
// This struct controls the weapon animations.
//
// Each entry is:
//   ammo/amunition type
//  upstate
//  downstate
// readystate
// atkstate, i.e. attack/fire/hit frame
// flashstate, muzzle flash
//
static weaponinfo_t g_weaponinfo[NUMWEAPONS] = {
    {// fist
     am_noammo, S_PUNCHUP, S_PUNCHDOWN, S_PUNCH, S_PUNCH1, S_NULL},
    {// pistol
     am_clip, S_PISTOLUP, S_PISTOLDOWN, S_PISTOL, S_PISTOL1, S_PISTOLFLASH},
    {// shotgun
     am_shell, S_SGUNUP, S_SGUNDOWN, S_SGUN, S_SGUN1, S_SGUNFLASH1},
    {// chaingun
     am_clip, S_CHAINUP, S_CHAINDOWN, S_CHAIN, S_CHAIN1, S_CHAINFLASH1},
    {// missile launcher
     am_misl, S_MISSILEUP, S_MISSILEDOWN, S_MISSILE, S_MISSILE1, S_MISSILEFLASH1},
    {// plasma rifle
     am_cell, S_PLASMAUP, S_PLASMADOWN, S_PLASMA, S_PLASMA1, S_PLASMAFLASH1},
    {// bfg 9000
     am_cell, S_BFGUP, S_BFGDOWN, S_BFG, S_BFG1, S_BFGFLASH1},
    {// chainsaw
     am_noammo, S_SAWUP, S_SAWDOWN, S_SAW, S_SAW1, S_NULL},
    {// super shotgun
     am_shell, S_DSGUNUP, S_DSGUNDOWN, S_DSGUN, S_DSGUN1, S_DSGUNFLASH1},
};

const weaponinfo_t* const weaponinfo = g_weaponinfo;

weaponinfo_t* DEH_EditWeaponInfo()
{
    static bool defaults = false;
    PER_GAME(defaults);
    if (!defaults) {
        defaults = true;
        // MBF21's flags for the original weapons.
        g_weaponinfo[wp_fist].flags = WPF_FLEEMELEE | WPF_AUTOSWITCHFROM | WPF_NOAUTOSWITCHTO;
        g_weaponinfo[wp_pistol].flags = WPF_AUTOSWITCHFROM;
        g_weaponinfo[wp_missile].flags = WPF_NOAUTOFIRE;
        g_weaponinfo[wp_bfg].flags = WPF_NOAUTOFIRE;
        g_weaponinfo[wp_chainsaw].flags = WPF_NOTHRUST | WPF_FLEEMELEE | WPF_NOAUTOSWITCHTO;
        // MBF21's ammo per shot (what A_ConsumeAmmo and its weapon
        // switching go by; the attacks keep the original amounts unless a
        // patch sets it).
        for (int w : {wp_pistol, wp_shotgun, wp_chaingun, wp_missile, wp_plasma})
            g_weaponinfo[w].ammopershot = 1;
        g_weaponinfo[wp_bfg].ammopershot = 40;
        g_weaponinfo[wp_supershotgun].ammopershot = 2;
    }
    return g_weaponinfo;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_weaponinfo);

} // namespace engine
