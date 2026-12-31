// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_tabs.h"

#include "core/doomdef.h"
#include "render/v_buttons.h"
#include "render/v_video.h"

#include <algorithm>
#include <string>

namespace engine {

namespace {

constexpr int kGap = 12; // between two titles
// The current title on a block of Doom's red: from kBlockAbove over its top
// to kBlockBelow under it, kBlockSide past each end.
constexpr int kBlockAbove = 3, kBlockBelow = 12, kBlockSide = 5;
constexpr int kBlockHeight = kBlockAbove + kBlockBelow;

// The palette's nearest to r, g, b (through what patches go through: the
// hardware's view behind keeps its index out).
byte colour(const byte* playpal, int r, int g, int b)
{
    return V_PatchRemap()[static_cast<byte>(V_NearestColour(playpal, r, g, b))];
}

} // namespace

void V_DrawTabs(const std::vector<std::string>& titles, int current, const V_Font& font, int y)
{
    const int count = static_cast<int>(titles.size());
    if (current < 0 || current >= count)
        return;
    auto width = [&](int i) { return font.width(titles[static_cast<std::size_t>(i)]); };
    const int shoulder = V_ButtonAdvance(V_ButtonChar(PadGlyph::L), true) - 1;
    const int buttonRoom = kHintEdge + shoulder + 6; // a button and a gap, each side
    const int space = V_UiWidth() - 2 * buttonRoom;
    int first = current;
    int last = current;
    int used = width(current);
    for (bool grew = true; grew;) {
        grew = false;
        if (last + 1 < count && used + kGap + width(last + 1) <= space) {
            used += kGap + width(++last);
            grew = true;
        }
        if (first > 0 && used + kGap + width(first - 1) <= space) {
            used += kGap + width(--first);
            grew = true;
        }
    }
    int x = (V_UiWidth() - used) / 2;
    for (int i = first; i <= last; ++i) {
        const int right = x + width(i);
        if (i == current)
            V_UiFill(x - kBlockSide, y - kBlockAbove, right - x + 2 * kBlockSide, kBlockHeight,
                     colour(font.playpal, 150, 20, 20));
        font.draw(x, y, titles[static_cast<std::size_t>(i)],
                  i == current ? V_Tone::White : V_Tone::Grey);
        x = right + kGap;
    }
    if (count > 1) {
        V_DrawButton(kHintEdge, y, V_ButtonChar(PadGlyph::L), font.playpal, true);
        V_DrawButton(V_UiWidth() - kHintEdge - shoulder, y, V_ButtonChar(PadGlyph::R), font.playpal,
                     true);
    }
}

int V_TopTabLineY()
{
    return std::max(kTopTabLeastLineY, (V_UiHeight() - ORIGHEIGHT) / 2);
}

// (The current one's block in the middle of the band over the edge, the
// edge's lit row over its line not the band's: as many rows over the block
// as under it, 4 rows over its letters and 4 under them.)
static int bandGap()
{
    return (V_TopTabLineY() - 1 - kBlockHeight) / 2;
}

int V_TopTabRowY()
{
    return bandGap() + kBlockAbove;
}

int V_TopTabBodyY()
{
    // (As far under the edge, its dark row under the line, as the block is
    // under the top.)
    return V_TopTabLineY() + 2 + bandGap();
}

int V_BottomLineY()
{
    return V_UiHeight() - V_TopTabLineY();
}

int V_UiHintNoteY()
{
    // The note and the buttons' line in the middle of the band under the
    // bottom edge (its lit row under the line), as the tabs are in the top
    // one: the note from its top, the buttons' line (kHintLineY's 12 under
    // it) 8 rows high with their pictures.
    constexpr int kBlock = (kHintLineY - kHintNoteY) + 8;
    const int band = V_UiHeight() - (V_BottomLineY() + 2);
    return V_BottomLineY() + 2 + (band - kBlock) / 2;
}

void V_DrawTabBar(const std::vector<std::string>& titles, int current, const V_Font& font)
{
    // (No band or edge: the tabs over the screen's picture.)
    V_DrawTabs(titles, current, font, V_TopTabRowY());
}

int V_DrawTopTabs(const std::vector<std::string>& titles, int current, const V_Font& font,
                  bool separator)
{
    if (separator)
        V_DrawTabBar(titles, current, font);
    else
        V_DrawTabs(titles, current, font, V_TopTabRowY());
    return V_TopTabBodyY();
}

} // namespace engine
