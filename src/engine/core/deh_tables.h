// SPDX-License-Identifier: GPL-2.0-or-later
//
// Write access to the game's data tables, for the DEHACKED loader only
// (d_deh.cpp). Everything else reads them through their read-only views
// (states, mobjinfo, sprnames, weaponinfo, maxammo). Each is defined next
// to the table it opens.
//
#pragma once

#include "core/d_items.h"
#include "core/info.h"

namespace engine {

state_t* DEH_EditStates();          // numstates (info.cpp)
mobjinfo_t* DEH_EditMobjInfo();     // nummobjtypes (info.cpp)
const char** DEH_EditSpriteNames(); // numsprnames (info.cpp)
// DSDHacked: room for `count` states, sprites or things (new ones with
// DSDHacked's defaults; the pointers above change).
void DEH_GrowStates(int count);
void DEH_GrowSprites(int count);
void DEH_GrowMobjInfo(int count);
weaponinfo_t* DEH_EditWeaponInfo(); // NUMWEAPONS (d_items.cpp)
int* DEH_EditMaxAmmo();             // NUMAMMO (p_inter.cpp)
int* DEH_EditClipAmmo();            // NUMAMMO (p_inter.cpp)
// Par times, seconds: Doom's episodes 1-9 maps 1-9, Doom II's maps 1-32
// (g_game.cpp). Null outside the table.
int* DEH_EditPar(int episode, int map);
int* DEH_EditCommercialPar(int map);

} // namespace engine
