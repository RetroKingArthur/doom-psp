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
constexpr int kBlockAbove = 3, kBlockBelow = 11, kBlockSide = 5;
constexpr int kBlockHeight = kBlockAbove + kBlockBelow;

// The palette's nearest to r, g, b (through what patches go through: the
// hardware's view behind keeps its index out).
byte colour(const byte* playpal, int r, int g, int b)
{
    return V_PatchRemap()[static_cast<byte>(V_NearestColour(playpal, r, g, b))];
}

// A band from `edge` (the room's top or bottom) to the line `rows` away:
// charcoal (grey: the game's letters and picture keep the colour).
void drawBand(int edge, int rows, int step, const byte* playpal)
{
    const byte charcoal = colour(playpal, 26, 26, 28);
    for (int d = 0; d < rows; ++d)
        V_UiFill(0, edge + d * step, V_UiWidth(), 1, charcoal);
}

// The frame's edge on the picture's top (`top`) or bottom edge at y: a grey
// line, lit on its outer side, a dark row on the picture's.
void drawEdge(int y, bool top, const byte* playpal)
{
    const int out = top ? -1 : 1;
    V_UiFill(0, y + out, V_UiWidth(), 1, colour(playpal, 150, 150, 150));
    V_UiFill(0, y, V_UiWidth(), 1, colour(playpal, 96, 96, 96));
    V_UiFill(0, y - out, V_UiWidth(), 1, colour(playpal, 0, 0, 0));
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

// (The current one's block in the middle of the band over the line: as
// many rows over it as under it.)
static int bandGap()
{
    return (V_TopTabLineY() - kBlockHeight) / 2;
}

int V_TopTabRowY()
{
    return bandGap() + kBlockAbove;
}

int V_TopTabBodyY()
{
    // (As far under the line as the block is under the top.)
    return V_TopTabLineY() + 1 + bandGap();
}

void V_DrawTabLine(int y, const byte* playpal)
{
    V_UiFill(0, y, V_UiWidth(), 1, colour(playpal, 120, 30, 30));
}

int V_BottomLineY()
{
    return V_UiHeight() - V_TopTabLineY();
}

void V_DrawFrameBands(const byte* playpal)
{
    const int top = V_TopTabLineY(), bottom = V_BottomLineY();
    drawBand(0, top, 1, playpal);
    drawEdge(top, true, playpal);
    drawBand(V_UiHeight() - 1, V_UiHeight() - 1 - bottom, -1, playpal);
    drawEdge(bottom, false, playpal);
}

void V_DrawTabBar(const std::vector<std::string>& titles, int current, const V_Font& font)
{
    drawBand(0, V_TopTabLineY(), 1, font.playpal);
    V_DrawTabs(titles, current, font, V_TopTabRowY());
    drawEdge(V_TopTabLineY(), true, font.playpal);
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
