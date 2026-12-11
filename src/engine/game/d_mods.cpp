// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_mods.h"

namespace engine {

bool D_ModFits(const CatalogMod& mod, const CatalogEntry& game)
{
    if (mod.needs || game.needs || game.mode == shareware)
        return false;
    // (DOOM II's on DOOM's games too: what is missing there is DOOM II's
    // own monsters' pictures, and DOOM's levels have none of them.)
    return mod.fits != ModFits::Doom || game.mode != commercial;
}

bool D_ModMadeForOther(const CatalogMod& mod, const CatalogEntry& game)
{
    return (mod.fits == ModFits::Doom2 && game.mode != commercial) ||
           (mod.fits == ModFits::Doom && game.mode == commercial);
}

CatalogEntry D_WithMods(const CatalogEntry& game, std::vector<CatalogMod> mods)
{
    CatalogEntry e = game;
    e.mods = std::move(mods);
    if (e.mods.empty())
        return e;
    if (e.mods.size() == 1 && e.mods[0].home == game.key) {
        e.saveId = e.mods[0].homeSaveId; // (its saves from before)
    } else {
        std::string key = game.key;
        for (const CatalogMod& m : e.mods)
            key += "|" + m.key;
        e.saveId = D_SaveIdFor(game.saveId.empty() ? game.title : game.saveId, key);
    }
    return e;
}

std::string D_EntryTitle(const CatalogEntry& entry)
{
    std::string title = entry.title;
    for (const CatalogMod& m : entry.mods)
        title += " + " + m.title;
    return title;
}

} // namespace engine
