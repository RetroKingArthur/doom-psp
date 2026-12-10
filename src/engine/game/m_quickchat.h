// SPDX-License-Identifier: GPL-2.0-or-later
//
// Quick chat (SELECT held in a network game): the player's own messages,
// a list for co-op and one for deathmatch (the game's mode picks which),
// edited in the launcher (OPTIONS: MULTIPLAYER: QUICK CHAT). Kept in
// quickchat.txt in the save directory:
//
//   [CO-OP]
//   I'M OK.
//   [DEATHMATCH]
//   YOU SUCK!
//
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace engine {

constexpr std::size_t kQuickChatMessages = 10; // a list's most
constexpr std::size_t kQuickChatLength = 30;   // a message's most

// The list for that mode (read once; Doom's own messages until edited).
std::vector<std::string>& M_QuickChat(bool deathmatch);
// Both lists as quickchat.txt holds them (Doom's own when it has none).
std::string M_QuickChatText();
// Both lists written back.
void M_SaveQuickChat();

} // namespace engine
