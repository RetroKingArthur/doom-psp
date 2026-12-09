// SPDX-License-Identifier: GPL-2.0-or-later
//
// Values the original executable had as constants and DEHACKED patches
// change (the Misc section, d_deh.cpp). The defaults are vanilla Doom's.
//
#pragma once

namespace engine {

struct DehMisc
{
    int initialHealth = 100; // a new or reborn player
    int initialBullets = 50; //
    int maxHealth = 200;     // what health bonuses go up to
    int maxArmor = 200;      // what armor bonuses go up to
    int greenArmorClass = 1; // the green armor (and armor bonuses with none)
    int blueArmorClass = 2;  // the blue armor and the megasphere
    int maxSoulsphere = 200; //
    int soulsphereHealth = 100;
    int megasphereHealth = 200;
    int godModeHealth = 100; // iddqd
    int idfaArmor = 200;
    int idfaArmorClass = 2;
    int idkfaArmor = 200;
    int idkfaArmorClass = 2;
    int bfgCellsPerShot = 40;
    bool speciesInfighting = false; // a monster's missile hurts its own kind
};

namespace deh_internal {
// Read it through DEH_Misc(); only the DEHACKED loader changes it.
extern DehMisc g_misc;
} // namespace deh_internal

inline const DehMisc& DEH_Misc()
{
    return deh_internal::g_misc;
}

} // namespace engine
