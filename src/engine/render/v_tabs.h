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

#include "core/doomtype.h"

#include <functional>
#include <string>
#include <vector>

namespace engine {

// How a screen writes its titles (in the frame's pixels), and the palette
// it is shown with (768 bytes).
struct V_TabFont
{
    const byte* playpal;
    std::function<int(const std::string& text)> width;
    std::function<void(int x, int y, const std::string& text, bool current)> draw;
};

// On a screen without a heading: the tabs at its top; with `separator`, a
// line across the whole frame under them. Returns where what the tab shows
// begins (the same with the line or without).
int V_DrawTopTabs(const std::vector<std::string>& titles, int current, const V_TabFont& font,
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
void V_DrawTabs(const std::vector<std::string>& titles, int current, const V_TabFont& font,
                int y = kTabRowY);

// The tab `direction` (-1: L, +1: R) from the current one, round.
constexpr int V_TurnTab(int current, int direction, int count)
{
    return (current + direction + count) % count;
}

} // namespace engine
