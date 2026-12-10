// SPDX-License-Identifier: GPL-2.0-or-later
//
// The bots made (CUSTOMIZATION: BOTS), kept in bots.txt: a line each, its
// NAME, SKILL (0-4) and ICON split by tabs. None saved: the installation's
// three.
//
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace engine::launcher {

// A bot made: what it is called, how well it plays, its picture.
struct BotProfile
{
    std::string name;
    int skill = 2;    // 0 EASY .. 4 NIGHTMARE
    std::string icon; // a PNG under the data directory (icons/...); empty: its colour's head
};

constexpr std::size_t kMaxBots = 16;

class BotList : public std::vector<BotProfile>
{
public:
    // The list as bots.txt has it (none: the installation's three).
    static BotList read();
    void load() { *this = read(); }
    void save() const;
    // A new bot's name: the first of the usual ones not taken, else BOT n.
    std::string newName() const;
};

} // namespace engine::launcher
