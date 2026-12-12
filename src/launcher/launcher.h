// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: the first screen, before any game is loaded. Lists the
// catalogue (d_catalog.h) grouped by game, the picked entry's title picture
// behind it, and returns what the player chose. The choice is remembered
// and offered first next time.
//
// Not part of the engine (src/launcher, beside src/engine): D_DoomMain runs
// it (ChooseGame) before any game is loaded, and the engine knows nothing
// else of it.
//
#pragma once

#include "game/d_catalog.h"

#include <string>
#include <vector>

namespace engine {

// Shows the launcher until an entry is picked. The catalogue must hold at
// least one playable entry. netArgs: the network game's arguments when
// ONLINE (joining, or HOST A GAME) started it (-local, -host <players>, -join,
// -skill, -warp, -deathmatch...; sys/i_net), else empty.
// `news`: what is new in the catalogue, said once on the list ("" nothing).
// False, and nothing chosen: files were added or deleted (ADD MODS), the
// catalogue to be made again.
bool D_RunLauncher(const Catalog& catalog, const std::string& news, CatalogEntry& chosen,
                   std::vector<std::string>& netArgs);

// What `now` has that `before` had not, in a line ("" nothing).
std::string D_CatalogNews(const Catalog& before, const Catalog& now);

// Whether the catalogue has anything playable.
bool D_CatalogPlayable(const Catalog& catalog);

} // namespace engine
