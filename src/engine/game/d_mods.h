// SPDX-License-Identifier: GPL-2.0-or-later
//
// Gameplay mods (d_catalog.h: CatalogMod) on a game: which games a mod
// fits, and the game with mods on top, as the launcher starts it.
//
// With mods a game is another game for what it keeps: its saves, cache and
// progress are its own (a save made with Crispy n Brutal does not load
// without it), except a mod on the game it ran on in earlier versions,
// which keeps what it made there.
//
#pragma once

#include "game/d_catalog.h"

#include <string>
#include <vector>

namespace engine {

// Whether the mod can be turned on for the game: never on the shareware
// game, nor with something it needs missing; one made for DOOM II on
// DOOM's games too (D_ModMadeForOther), not one for DOOM on DOOM II's.
bool D_ModFits(const CatalogMod& mod, const CatalogEntry& game);
// Whether the game is not of the kind the mod was made for (a DOOM II mod
// on DOOM: its DOOM II things have no pictures there).
bool D_ModMadeForOther(const CatalogMod& mod, const CatalogEntry& game);

// `game` (without mods) with these on top, in this order: its files and
// patches, then each mod's; its own saves.
CatalogEntry D_WithMods(const CatalogEntry& game, std::vector<CatalogMod> mods);

// Its title with its mods' ("DOOM II: HELL ON EARTH + CRISPY N BRUTAL").
std::string D_EntryTitle(const CatalogEntry& entry);

} // namespace engine
