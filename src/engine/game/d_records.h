// SPDX-License-Identifier: GPL-2.0-or-later
//
// Which levels of a game were finished, at each skill: a level counts when
// it is left by its exit in a game played fairly (started from NEW GAME or
// the title screen, no level chosen, no cheat: g_game decides), and GAME
// DETAILS shows them. A file a game in the save directory,
// RECORDS/<game>.TXT (its folder's name: DC_GameFolder), a line a level
// finished, "<skill 1-5> <map>": not in the cache (clearing it keeps them).
#pragma once

#include <array>
#include <string>
#include <vector>

namespace engine {

constexpr int kRecordSkills = 5; // I'M TOO YOUNG TO DIE ... NIGHTMARE!

// The game played (its save id, else its title: as DC_SetGame).
void DR_SetGame(const std::string& game);
// The game played's `map` finished at `skill` (0-4): kept (once).
void DR_Finished(int skill, const std::string& map);
// A game's levels finished, by skill (0-4), each in the order finished.
std::array<std::vector<std::string>, kRecordSkills> DR_Read(const std::string& game);

} // namespace engine
