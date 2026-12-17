// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_tabs.h"

#include "core/doomdef.h"
#include "render/v_buttons.h"
#include "render/v_video.h"

#include <algorithm>

namespace engine {

namespace {

constexpr int kGap = 12; // between two titles

// A line from x to `right`, in the palette's nearest to that grey.
void drawLine(int x, int right, int y, int grey, const byte* playpal)
{
    const byte colour =
        V_PatchRemap()[static_cast<byte>(V_NearestColour(playpal, grey, grey, grey))];
    std::fill(screens[0] + y * SCREENWIDTH + std::max(x, 0),
              screens[0] + y * SCREENWIDTH + std::min(right, SCREENWIDTH), colour);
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
    const int space = SCREENWIDTH - 2 * buttonRoom;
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
    int x = (SCREENWIDTH - used) / 2;
    for (int i = first; i <= last; ++i) {
        const int right = x + width(i);
        font.draw(x, y, titles[static_cast<std::size_t>(i)],
                  i == current ? V_Tone::White : V_Tone::Grey);
        if (i == current)
            drawLine(x, right, y + 9, 255, font.playpal);
        x = right + kGap;
    }
    if (count > 1) {
        V_DrawButton(kHintEdge, y, V_ButtonChar(PadGlyph::L), font.playpal, true);
        V_DrawButton(SCREENWIDTH - kHintEdge - shoulder, y, V_ButtonChar(PadGlyph::R), font.playpal,
                     true);
    }
}

int V_DrawTopTabs(const std::vector<std::string>& titles, int current, const V_Font& font,
                  bool separator)
{
    V_DrawTabs(titles, current, font, kTopTabRowY);
    if (separator)
        drawLine(0, SCREENWIDTH, kTopTabLineY, 85, font.playpal); // (the buttons' grey)
    return kTopTabBodyY;
}

} // namespace engine
