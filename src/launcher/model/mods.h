// SPDX-License-Identifier: GPL-2.0-or-later
//
// The level pack chosen and the gameplay mods on, for each game (GAME
// DETAILS' MAPS and MODS pages), kept in mods.txt: a line a game, its key,
// then "maps=" and its pack's key if one is chosen, then its mods' keys in
// the order they load, split by tabs. A pack or mod gone from the Memory
// Stick stays listed (it is back when its files are).
//
#pragma once

#include <map>
#include <string>
#include <vector>

namespace engine::launcher {

class ModChoices
{
public:
    void load();
    void save() const;
    // The mods on for the game (keys, in load order).
    const std::vector<std::string>& of(const std::string& game) const;
    // Whether the game has a line (a choice made, even of none).
    bool known(const std::string& game) const { return on_.count(game) != 0; }
    bool isOn(const std::string& game, const std::string& mod) const;
    // On (after those on already) or off.
    void set(const std::string& game, const std::string& mod, bool on);
    // The level pack chosen for the game ("": none, its own levels).
    std::string maps(const std::string& game) const;
    void setMaps(const std::string& game, const std::string& maps);
    // The pack and mods at once (MY GAMES' SAVE); a game's line gone.
    void setAll(const std::string& game, const std::string& maps, std::vector<std::string> mods);
    void forget(const std::string& game);

private:
    std::map<std::string, std::vector<std::string>> on_;
    std::map<std::string, std::string> maps_;
};

} // namespace engine::launcher
