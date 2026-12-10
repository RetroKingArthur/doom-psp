// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the launcher remembers between runs: the entry last chosen
// (launch.txt: offered first next time) and the game marked CURRENTLY
// PLAYING (playing.txt, Square in the list: the launcher opens on it).
//
#pragma once

#include <string>

namespace engine::launcher {

std::string choicePath();
std::string playingPath();
// The key in a file of the save directory (empty: none).
std::string keyIn(const std::string& path);
// The entry last chosen (empty: none).
std::string rememberedKey();

} // namespace engine::launcher
