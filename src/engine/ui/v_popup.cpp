// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/v_popup.h"

#include "core/doomdef.h"
#include "render/v_ui.h"
#include "render/v_video.h"

#include <algorithm>

namespace engine {

namespace {

constexpr int kRow = 11;    // a row's (a choice's) height
constexpr int kPad = 10;    // the box's room inside its edge
constexpr int kMarker = 10; // the > before the one being chosen
constexpr int kSide = 24;   // the screen's room round the box
constexpr char kNow[] = "NOW";

// A grey of the palette (through what patches go through: the hardware's
// view behind keeps its index out).
byte grey(const byte* playpal, int level)
{
    return V_PatchRemap()[static_cast<byte>(V_NearestColour(playpal, level, level, level))];
}

std::string hintLine(std::vector<V_Hint> hints)
{
    std::stable_sort(hints.begin(), hints.end(), [](const V_Hint& a, const V_Hint& b) {
        return V_HintRank(V_ButtonChar(a.button)) < V_HintRank(V_ButtonChar(b.button));
    });
    std::string line;
    for (const V_Hint& h : hints)
        if (!h.action.empty())
            line += (line.empty() ? "" : "   ") + std::string(1, V_ButtonChar(h.button)) + " " +
                    h.action;
    return line;
}

std::string valueOf(const SettingRow& row)
{
    if (row.value.empty())
        return {};
    return row.fixed || row.listed ? row.value : "< " + row.value + " >";
}

} // namespace

void V_DrawPopup(const V_Popup& popup, const V_Font& font)
{
    const bool list = popup.rows.empty();
    const int count = static_cast<int>(list ? popup.choices.size() : popup.rows.size());
    const int screenW = V_UiWidth(), screenH = V_UiHeight();

    if (popup.dim && font.dark)
        V_UiRemap(0, 0, screenW, screenH, font.dark);

    const int chosen = std::clamp(popup.chosen, 0, std::max(0, count - 1));
    const std::string about = !popup.about.empty() || list || popup.rows.empty()
                                  ? popup.about
                                  : popup.rows[static_cast<std::size_t>(chosen)].note;
    const std::string hints = hintLine(popup.hints);

    // As wide as what it holds (its rows: a name and its value apart),
    // minWidth at the least, the screen's room at the most.
    int widest = 0;
    if (list)
        for (const std::string& name : popup.choices)
            widest = std::max(widest, font.width(name) + font.width(kNow) + 16);
    else
        for (const SettingRow& row : popup.rows)
            widest = std::max(widest, font.width(row.name) + font.width(valueOf(row)) + 16);
    const int width = std::clamp(
        std::max({widest + kMarker + 2 * kPad, font.width(popup.title) + 2 * kPad,
                  font.width(about) + 2 * kPad, font.width(hints) + 2 * kPad, popup.minWidth}),
        0, screenW - 2 * kSide);
    // Title, about (none: no room for it), a line; the rows; a line, the
    // buttons.
    const int head = 12 + (about.empty() ? 0 : 11) + 7;
    constexpr int kFoot = 7 + 9;
    const int room = (screenH - 2 * kSide - 2 * kPad - head - kFoot) / kRow;
    const int visible = std::max(1, std::min(count, room));
    const int height = 2 * kPad + head + visible * kRow + kFoot;
    const int left = (screenW - width) / 2, top = (screenH - height) / 2;
    const int right = left + width;

    // The box: dark, a grey edge and a darker one inside it.
    const byte edge = grey(font.playpal, 120), inner = grey(font.playpal, 40);
    V_UiFill(left, top, width, height, edge);
    V_UiFill(left + 1, top + 1, width - 2, height - 2, inner);
    V_UiFill(left + 2, top + 2, width - 4, height - 4, grey(font.playpal, 12));

    int y = top + kPad;
    const std::string title = V_FitText(font, popup.title, width - 2 * kPad);
    font.draw((screenW - font.width(title)) / 2, y, title, V_Tone::Gold);
    y += 12;
    if (!about.empty()) {
        const std::string shown = V_FitText(font, about, width - 2 * kPad);
        font.draw((screenW - font.width(shown)) / 2, y, shown, V_Tone::Grey);
        y += 11;
    }
    V_UiFill(left + kPad, y, width - 2 * kPad, 1, inner);
    y += 7;

    // The rows (scrolled to the one chosen when more than fit).
    const int first = std::clamp(chosen - visible / 2, 0, std::max(0, count - visible));
    const byte bar = grey(font.playpal, 44);
    for (int i = first; i < first + visible && i < count; ++i, y += kRow) {
        const bool at = i == chosen;
        if (at)
            V_UiFill(left + kPad - 4, y - 2, width - 2 * kPad + 8, kRow, bar);
        const int x = left + kPad + kMarker;
        if (at)
            font.draw(x - kMarker, y, ">", V_Tone::White);
        if (list) {
            const bool now = i == popup.current;
            const std::string name = V_FitText(font, popup.choices[static_cast<std::size_t>(i)],
                                               right - kPad - x - font.width(kNow) - 8);
            font.draw(x, y, name, at ? V_Tone::White : now ? V_Tone::Gold : V_Tone::Warn);
            if (now)
                font.draw(right - kPad - font.width(kNow), y, kNow, V_Tone::Grey);
            continue;
        }
        const SettingRow& row = popup.rows[static_cast<std::size_t>(i)];
        font.draw(x, y, row.name, at ? V_Tone::White : row.fixed ? V_Tone::Grey : V_Tone::Warn);
        const std::string value =
            V_FitText(font, valueOf(row), right - kPad - x - font.width(row.name) - 8);
        font.draw(right - kPad - font.width(value), y, value,
                  at && !row.fixed ? V_Tone::White : V_Tone::Grey);
    }
    // (More above or below: a mark at the rows' edge.)
    const int rowsTop = top + kPad + head, rowsBottom = rowsTop + visible * kRow;
    if (first > 0)
        V_UiFill(screenW / 2 - 4, rowsTop - 4, 9, 1, edge);
    if (first + visible < count)
        V_UiFill(screenW / 2 - 4, rowsBottom - 1, 9, 1, edge);

    y = rowsBottom + 1;
    V_UiFill(left + kPad, y, width - 2 * kPad, 1, inner);
    y += 6;
    font.draw((screenW - font.width(hints)) / 2, y, hints, V_Tone::Grey);
}

} // namespace engine
