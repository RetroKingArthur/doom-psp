// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's list: its rows (a heading, or a game in its versions) in
// tabs.
//
#pragma once

#include "game/d_catalog.h"

#include <string>
#include <vector>

namespace engine::launcher {

// The games in tabs: ALL (every game, under its group's heading, as one
// list), then one a group (DOOM, DOOM II, FINAL DOOM, ...). Left and right
// (or L and R) switch tabs, up and down choose in the tab's list.
struct Row
{
    const CatalogGroup* group = nullptr; // a heading (in ALL)
    // A game, or its versions (the same game from several releases, one
    // row: left/right choose the version).
    std::vector<const CatalogEntry*> versions;
    bool isGame() const { return !versions.empty(); }
};

struct Tab
{
    std::string title;
    std::vector<Row> rows;
    int selected = 0; // the chosen row
    int top = 0;      // the first row shown
};

} // namespace engine::launcher
