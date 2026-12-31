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
// one, which is underlined; L and R when there are several. The launcher's
// at the top (no heading), as V_DrawTopTabs' are: what the tab shows from
// kTabBodyY.
constexpr int kTabRowY = kTopTabRowY;
void V_DrawTabs(const std::vector<std::string>& titles, int current, const V_Font& font,
                int y = kTabRowY);

// The line across the whole frame under tabs (V_DrawTopTabs' separator), at y.
void V_DrawTabLine(int y, const byte* playpal);
// Under V_DrawTabs' titles at y, as under the top tabs: and what the tab
// shows that far under it again (kTabBodyY, under kTabRowY's).
constexpr int kTabLineBelow = kTopTabLineY - kTopTabRowY;
constexpr int kTabBodyY = kTabRowY + kTabLineBelow + (kTopTabBodyY - kTopTabLineY);

// The tab `direction` (-1: L, +1: R) from the current one, round.
constexpr int V_TurnTab(int current, int direction, int count)
{
    return (current + direction + count) % count;
}

} // namespace engine
