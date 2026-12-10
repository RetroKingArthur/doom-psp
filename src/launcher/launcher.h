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
const CatalogEntry& D_RunLauncher(const std::vector<CatalogGroup>& catalog,
                                  std::vector<std::string>& netArgs);

// Whether the catalogue has anything playable.
bool D_CatalogPlayable(const std::vector<CatalogGroup>& catalog);

} // namespace engine
