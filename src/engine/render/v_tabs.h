// SPDX-License-Identifier: GPL-2.0-or-later
//
// A screen's tabs, the same on every screen, the launcher's and the game's:
// the titles in the middle, L and R at the edges. A screen keeps its titles
// and which is current; to add a tab is to add its title:
//
//   const int top = V_DrawTopTabs(titles, current, font, true); // the rest from top
//   current = V_TurnTab(current, direction, count);             // on L and R
//
#pragma once

#include "render/v_font.h"

#include <string>
#include <vector>

namespace engine {

// On a screen without a heading: the tabs at its top; with `separator`, a
// line across the whole frame under them. Returns where what the tab shows
// begins (the same with the line or without).
int V_DrawTopTabs(const std::vector<std::string>& titles, int current, const V_Font& font,
                  bool separator);
// (What it returns, for a screen's layout.)
constexpr int kTopTabRowY = 9;
constexpr int kTopTabLineY = kTopTabRowY + 15;
constexpr int kTopTabBodyY = kTopTabLineY + 7;

// The tabs alone, the titles' top at y: as many as fit round the current
// one, which is underlined; L and R when there are several. Under a heading
// at kTabRowY, what the tab shows from kTabBodyY.
constexpr int kTabRowY = 21;
constexpr int kTabBodyY = 36;
void V_DrawTabs(const std::vector<std::string>& titles, int current, const V_Font& font,
                int y = kTabRowY);

// The tab `direction` (-1: L, +1: R) from the current one, round.
constexpr int V_TurnTab(int current, int direction, int count)
{
    return (current + direction + count) % count;
}

} // namespace engine
