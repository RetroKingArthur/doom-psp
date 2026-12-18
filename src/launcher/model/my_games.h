// SPDX-License-Identifier: GPL-2.0-or-later
//
// The player's own games (OPTIONS: MY GAMES), kept in mygames.txt: a line
// each, its KEY, NAME, GAME (the key of the game it is made from) and LABEL
// (the tab it is listed in: a group's, as DOOM II, or one of the player's
// own) and BACKGROUND (MyGame::background), split by tabs. Its level pack
// and mods are mods.txt's, under its key, as a game's are.
//
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace engine::launcher {

struct MyGame
{
    std::string key;   // "MY1": its own (mods.txt, the remembered choice)
    std::string name;  // as listed
    std::string game;  // the game it is made from (its key)
    std::string label; // the tab it is in
    // Its picture behind the launcher: "" its game's; "g:" and a game's key
    // (that game's), "w:" and a pack's or mod's (its title picture), "png:"
    // and a file of backgrounds/ (the player's own).
    std::string background;
};

constexpr std::size_t kMyNameLength = 32;
constexpr std::size_t kMyLabelLength = 16;

class MyGames : public std::vector<MyGame>
{
public:
    void load();
    void save() const;
    // Whether the key is one of the player's games' ("MY" and a number).
    static bool isMine(const std::string& key);
    const MyGame* find(const std::string& key) const;
    // A key no game has yet.
    std::string newKey() const;
};

} // namespace engine::launcher
