// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/v_popup.h"

#include "core/doomdef.h"
#include "render/v_footer.h"
#include "render/v_video.h"

#include <algorithm>

namespace engine {

void V_DrawPopup(const V_Popup& popup, const V_Font& font)
{
    constexpr int kSide = 36, kPad = 12, kRow = 10;
    const int rows = static_cast<int>(popup.rows.size());
    const int height = kPad + 12 + 12 + rows * kRow + 6 + 12 + kPad;
    const int left = kSide, right = SCREENWIDTH - kSide;
    const int top = (SCREENHEIGHT - height) / 2, bottom = top + height;

    // The box: dark, a grey edge (through what patches go through: the
    // hardware's view behind keeps its index out).
    const byte* const remap = V_PatchRemap();
    const byte fill = remap[static_cast<byte>(V_NearestColour(font.playpal, 16, 16, 16))];
    const byte edge = remap[static_cast<byte>(V_NearestColour(font.playpal, 110, 110, 110))];
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x)
            screens[0][y * SCREENPITCH + x] =
                y == top || y == bottom - 1 || x == left || x == right - 1 ? edge : fill;

    int y = top + kPad;
    font.draw((SCREENWIDTH - font.width(popup.title)) / 2, y, popup.title, V_Tone::Gold);
    y += 12;
    const std::string about =
        !popup.about.empty() || popup.rows.empty()
            ? popup.about
            : popup.rows[static_cast<std::size_t>(std::clamp(popup.chosen, 0, rows - 1))].note;
    const std::string aboutShown = V_FitText(font, about, right - left - 2 * kPad);
    font.draw((SCREENWIDTH - font.width(aboutShown)) / 2, y, aboutShown, V_Tone::Grey);
    y += 12;
    for (int i = 0; i < rows; ++i, y += kRow) {
        const SettingRow& row = popup.rows[static_cast<std::size_t>(i)];
        const bool chosen = i == popup.chosen;
        const int x = left + kPad + 10;
        if (chosen)
            font.draw(x - 10, y, ">", V_Tone::White);
        font.draw(x, y, row.name, chosen ? V_Tone::White : V_Tone::Warn);
        if (row.value.empty())
            continue;
        const std::string value = row.fixed ? row.value : "< " + row.value + " >";
        const std::string shown =
            V_FitText(font, value, right - kPad - x - font.width(row.name) - 8);
        font.draw(right - kPad - font.width(shown), y, shown,
                  chosen && !row.fixed ? V_Tone::White : V_Tone::Grey);
    }
    // Its buttons, in the screen's order, side by side in the middle.
    std::vector<V_Hint> hints = popup.hints;
    std::stable_sort(hints.begin(), hints.end(), [](const V_Hint& a, const V_Hint& b) {
        return V_HintRank(V_ButtonChar(a.button)) < V_HintRank(V_ButtonChar(b.button));
    });
    std::string line;
    for (const V_Hint& h : hints)
        if (!h.action.empty())
            line += (line.empty() ? "" : "   ") + std::string(1, V_ButtonChar(h.button)) + " " +
                    h.action;
    y += 6;
    font.draw((SCREENWIDTH - font.width(line)) / 2, y, line, V_Tone::Grey);
}

} // namespace engine
