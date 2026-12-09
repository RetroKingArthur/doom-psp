// SPDX-License-Identifier: GPL-2.0-or-later
//
// This player, in network games: an ID that stays the same (made from the
// hardware, one way: the hardware's address cannot be read back from it),
// a name (SETTINGS: YOUR NAME), and the icons kept on the Memory Stick
// (players/ in the save directory) so a player's is not sent again.
//
#pragma once

#include "net/net_extras.h"

#include <string>

namespace engine {

// This console's ID: a one-way hash of its hardware address (the same
// every time); without one, random, made once. Kept in player.id.
NetPlayerInfo::Id D_PlayerId();
std::string D_PlayerIdText(); // (hex)

// The name others see: SETTINGS' YOUR NAME, else the system's (the PSP's
// nickname), else PLAYER; as D_CleanName makes it.
std::string D_PlayerName();
// A name as the game can show it: upper case, the characters Doom's small
// font has (others '?'), at most `length` (a player's: kMaxPlayerName),
// trimmed.
constexpr std::size_t kMaxPlayerName = 12;
std::string D_CleanName(const std::string& name, std::size_t length = kMaxPlayerName);

// Icons kept between games, by their owner's ID and hash.
NetIconStore& D_IconStore();

} // namespace engine
