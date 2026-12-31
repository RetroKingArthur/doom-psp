// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: its WADs scanned (launcher/games/model/wad_scan) as it starts.
//
#include "launcher/launcher_class.h"
#include "launcher/loader.h"

namespace engine::launcher {

auto Launcher::scanWads() -> void
{
    if (wads_.done())
        return;
    // Every entry's IWAD and files (the scan takes each once).
    std::vector<std::string> paths;
    for (const Row& row : allRows_)
        for (const CatalogEntry* e : row.versions) {
            paths.push_back(e->iwad);
            paths.insert(paths.end(), e->files.begin(), e->files.end());
        }
    for (const CatalogMod& m : catalog_.mods) // (on or not: ONLINE may need them)
        paths.insert(paths.end(), m.files.begin(), m.files.end());
    for (const CatalogMaps& m : catalog_.maps)
        paths.insert(paths.end(), m.files.begin(), m.files.end());
    wads_.scan(paths, [](int /*done*/, int /*total*/) { L_Loader().tick(); });
}

} // namespace engine::launcher
