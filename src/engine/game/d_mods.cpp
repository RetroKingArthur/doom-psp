// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_mods.h"

#include <algorithm>
#include <cstdlib>

namespace engine {

bool D_MapsFit(const CatalogMaps& maps, const CatalogEntry& game)
{
    if (maps.needs || game.needs)
        return false;
    return std::find(maps.games.begin(), maps.games.end(), game.key) != maps.games.end();
}

bool D_ModFits(const CatalogMod& mod, const CatalogEntry& game)
{
    if (mod.needs || game.needs || game.mode == shareware)
        return false;
    if (!mod.games.empty()) // (its doompsp.txt's)
        return std::find(mod.games.begin(), mod.games.end(), game.gameId) != mod.games.end();
    // (DOOM II's on DOOM's games too: what is missing there is DOOM II's
    // own monsters' pictures, and DOOM's levels have none of them.)
    return mod.fits != ModFits::Doom || game.mode != commercial;
}

bool D_ModMadeForOther(const CatalogMod& mod, const CatalogEntry& game)
{
    if (!mod.games.empty())
        return false;
    return (mod.fits == ModFits::Doom2 && game.mode != commercial) ||
           (mod.fits == ModFits::Doom && game.mode == commercial);
}

CatalogEntry D_GameWith(const CatalogEntry& game, const CatalogMaps* maps,
                        std::vector<CatalogMod> mods)
{
    CatalogEntry e = game;
    e.mods = std::move(mods);
    if (maps) {
        e.levelPack = *maps;
        e.files = maps->files;
        e.dehFiles = maps->dehFiles;
        // Its levels, and the game's it does not replace (DTWID has no
        // episode 4: Ultimate DOOM's is played), unless UMAPINFO says
        // which there are.
        if (maps->ownOrder) {
            e.maps = maps->maps;
        } else {
            std::vector<std::string> all = game.maps;
            all.insert(all.end(), maps->maps.begin(), maps->maps.end());
            e.maps = D_LevelsInOrder(std::move(all));
        }
        // A new game: at its first level (a Master Level's on MAP25: there,
        // not at the game's MAP01).
        e.firstEpisode = 1;
        e.firstMap = 1;
        if (!maps->maps.empty()) {
            const std::string& first = maps->maps.front(); // MAPnn, or ExMy
            if (first.size() >= 5 && first.compare(0, 3, "MAP") == 0) {
                e.firstMap = static_cast<int>(std::strtol(first.c_str() + 3, nullptr, 10));
            } else if (first.size() == 4 && first[0] == 'E' && first[2] == 'M') {
                e.firstEpisode = first[1] - '0';
                e.firstMap = first[3] - '0';
            }
        }
    }
    if (!maps && e.mods.empty())
        return e;
    // What it kept as a game of its own, on that game: its saves' id.
    if (maps && e.mods.empty() && maps->home == game.key) {
        e.saveId = maps->homeSaveId;
    } else if (!maps && e.mods.size() == 1 && e.mods[0].home == game.key) {
        e.saveId = e.mods[0].homeSaveId;
    } else {
        std::string key = game.key + "|" + (maps ? maps->key : "");
        for (const CatalogMod& m : e.mods)
            key += "|" + m.key;
        e.saveId = D_SaveIdFor(game.saveId.empty() ? game.title : game.saveId, key);
    }
    return e;
}

std::string D_EntryTitle(const CatalogEntry& entry)
{
    std::string title = entry.title;
    if (entry.named)
        return title;
    if (!entry.levelPack.key.empty())
        title += " + " + entry.levelPack.title;
    for (const CatalogMod& m : entry.mods)
        title += " + " + m.title;
    return title;
}

} // namespace engine
