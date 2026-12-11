// SPDX-License-Identifier: GPL-2.0-or-later
//
// Level packs and gameplay mods (d_catalog.h: CatalogMaps, CatalogMod) on
// a game: which go on which game, and the game with them, as the launcher
// starts it.
//
// With either, a game is another game for what it keeps: its saves, cache
// and progress are its own (a save made with Crispy n Brutal does not load
// without it), except a pack or a mod alone on the game it ran on in
// earlier versions, which keeps what it made there.
//
#pragma once

#include "game/d_catalog.h"

#include <string>
#include <vector>

namespace engine {

// Whether the level pack can be chosen for the game: one of its games
// (CatalogMaps::games: its doompsp.txt's, or those with its textures), and
// nothing it needs missing.
bool D_MapsFit(const CatalogMaps& maps, const CatalogEntry& game);

// Whether the mod can be turned on for the game: never on the shareware
// game, nor with something it needs missing; one its doompsp.txt names;
// else one made for DOOM II on DOOM's games too (D_ModMadeForOther), not
// one for DOOM on DOOM II's.
bool D_ModFits(const CatalogMod& mod, const CatalogEntry& game);
// Whether the game is not of the kind the mod was made for (a DOOM II mod
// on DOOM: its DOOM II things have no pictures there).
bool D_ModMadeForOther(const CatalogMod& mod, const CatalogEntry& game);

// `game` (as listed: no pack, no mods) with this level pack (null: none)
// and these mods on top, in this order: the game, the pack's files and
// patches, then each mod's; its own saves; its levels the pack's and those
// of the game's it does not replace (all played).
CatalogEntry D_GameWith(const CatalogEntry& game, const CatalogMaps* maps,
                        std::vector<CatalogMod> mods);

// Its title with its pack's and mods' ("DOOM II: HELL ON EARTH + SCYTHE +
// CRISPY N BRUTAL").
std::string D_EntryTitle(const CatalogEntry& entry);

} // namespace engine
