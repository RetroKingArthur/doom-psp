// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/v_rows.h"

#include "core/doomdef.h"
#include "render/v_buttons.h"
#include "render/v_footer.h"
#include "render/v_video.h"

#include <algorithm>
#include <string>

namespace engine {

namespace {

constexpr int kRowHeight = 10;
constexpr int kName = kHintEdge + 20; // where a name begins,
constexpr int kSetIn = 10;            // one of the row above's further in

// At the right edge: where the `visible` rows from `first` are among `count`.
void drawScrollBar(int top, int first, int visible, int count, const byte* playpal)
{
    constexpr int kWidth = 2;
    const byte* const remap = V_PatchRemap();
    const auto colour = [&](int grey) {
        return remap[static_cast<byte>(V_NearestColour(playpal, grey, grey, grey))];
    };
    const byte track = colour(48), shown = colour(160);
    const int height = visible * kRowHeight;
    const int from = height * first / count, to = height * (first + visible) / count;
    for (int y = 0; y < height; ++y)
        std::fill_n(screens[0] + (top + y) * SCREENPITCH + SCREENWIDTH - kHintEdge / 2 - 1, kWidth,
                    y >= from && y < to ? shown : track);
}

} // namespace

void V_DrawSettingRows(const std::vector<SettingRow>& rows, int chosen, int top, const V_Font& font)
{
    const int count = static_cast<int>(rows.size());
    const int visible = std::min(count, (V_HintNoteY() - top) / kRowHeight);
    // (The row after the one chosen in view too.)
    const int first = std::clamp(chosen - visible + 2, 0, count - visible);
    if (visible < count)
        drawScrollBar(top, first, visible, count, font.playpal);
    for (int i = first; i < first + visible; ++i) {
        const SettingRow& row = rows[static_cast<std::size_t>(i)];
        const int y = top + (i - first) * kRowHeight;
        const int x = kName + (row.sub ? kSetIn : 0);
        if (i == chosen)
            font.draw(x - 10, y, ">", V_Tone::White);
        font.draw(x, y, row.name,
                  i == chosen ? V_Tone::White
                  : row.fixed ? V_Tone::Grey
                              : V_Tone::Warn);
        if (!row.action.empty() && row.value.empty())
            continue;
        const int right = SCREENWIDTH - kHintEdge;
        const std::string value = V_FitText(font, row.fixed ? row.value : "< " + row.value + " >",
                                            right - x - font.width(row.name) - 12);
        font.draw(right - font.width(value), y, value,
                  i == chosen && !row.fixed ? V_Tone::White : V_Tone::Grey);
    }
}

} // namespace engine
