// SPDX-License-Identifier: GPL-2.0-or-later
//
// Which gameplay mods are on for which game (GAME DETAILS' MODS page), kept
// in mods.txt: a line a game, its key then its mods' keys, split by tabs,
// in the order they load. A mod gone from the Memory Stick stays listed (it
// is back on when its files are).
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

private:
    std::map<std::string, std::vector<std::string>> on_;
};

} // namespace engine::launcher
