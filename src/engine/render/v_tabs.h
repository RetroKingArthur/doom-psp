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
// Where they go, worked out from the room (the UI's, or the frame's): the
// line on the classic picture's top (the launcher's background: the room's
// middle 200 rows; not above kTopTabLeastLineY, on a frame no taller than
// the picture), the tabs in the middle of the band over it (as many rows
// over their letters as under their underline), and what the tab shows as
// far under the line.
constexpr int kTopTabLeastLineY = 24;
int V_TopTabLineY();
int V_TopTabRowY();
int V_TopTabBodyY();

// The tabs alone, the titles' top at y: as many as fit round the current
// one, which is underlined; L and R when there are several. The launcher's
// at the top (no heading), as V_DrawTopTabs' are.
void V_DrawTabs(const std::vector<std::string>& titles, int current, const V_Font& font,
                int y = V_TopTabRowY());

// The room's bottom part, under the classic picture's middle 200 rows (as
// many rows as over them: V_TopTabLineY), where the launcher's note and
// buttons are, in its middle (V_HintNoteY's while the UI is on).
int V_BottomLineY();
int V_UiHintNoteY();
// The tabs at the top, over the screen's picture: the current one on a
// block of Doom's red (what V_DrawTopTabs draws with its separator).
void V_DrawTabBar(const std::vector<std::string>& titles, int current, const V_Font& font);

// The tab `direction` (-1: L, +1: R) from the current one, round.
constexpr int V_TurnTab(int current, int direction, int count)
{
    return (current + direction + count) % count;
}

} // namespace engine
