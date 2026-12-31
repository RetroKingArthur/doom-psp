// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/v_choices.h"

#include "core/doomdef.h"
#include "render/v_ui.h"
#include "render/v_video.h"

#include <algorithm>

namespace engine {

namespace {

constexpr int kRow = 11;    // a choice's height
constexpr int kPad = 10;    // the box's room inside its edge
constexpr int kMarker = 10; // the > before the one being chosen
constexpr int kMinWidth = 200, kSide = 24;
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

} // namespace

void V_DrawChoices(const V_Choices& choices, const V_Font& font)
{
    const int count = static_cast<int>(choices.names.size());
    const int screenW = V_UiWidth(), screenH = V_UiHeight();

    // What is behind it, a step darker.
    if (font.dark)
        V_UiRemap(0, 0, screenW, screenH, font.dark);

    const std::string hints = hintLine(choices.hints);
    int widest = 0;
    for (const std::string& name : choices.names)
        widest = std::max(widest, font.width(name));
    const int width = std::clamp(
        std::max({widest + kMarker + font.width(kNow) + 16 + 2 * kPad,
                  font.width(choices.title) + 2 * kPad, font.width(choices.about) + 2 * kPad,
                  font.width(hints) + 2 * kPad, kMinWidth}),
        0, screenW - 2 * kSide);
    // Title, about (none: no room for it), a line; the choices; a line, the
    // buttons.
    const int kHead = 12 + (choices.about.empty() ? 0 : 11) + 7;
    constexpr int kFoot = 7 + 9;
    const int room = (screenH - 2 * kSide - 2 * kPad - kHead - kFoot) / kRow;
    const int visible = std::max(1, std::min(count, room));
    const int height = 2 * kPad + kHead + visible * kRow + kFoot;
    const int left = (screenW - width) / 2, top = (screenH - height) / 2;
    const int right = left + width;

    // The box: dark, a grey edge and a darker one inside it.
    const byte edge = grey(font.playpal, 120), inner = grey(font.playpal, 40);
    V_UiFill(left, top, width, height, edge);
    V_UiFill(left + 1, top + 1, width - 2, height - 2, inner);
    V_UiFill(left + 2, top + 2, width - 4, height - 4, grey(font.playpal, 12));

    int y = top + kPad;
    font.draw((screenW - font.width(choices.title)) / 2, y, choices.title, V_Tone::Gold);
    y += 12;
    if (!choices.about.empty()) {
        const std::string about = V_FitText(font, choices.about, width - 2 * kPad);
        font.draw((screenW - font.width(about)) / 2, y, about, V_Tone::Grey);
        y += 11;
    }
    V_UiFill(left + kPad, y, width - 2 * kPad, 1, inner);
    y += 7;

    const int first = std::clamp(choices.at - visible / 2, 0, std::max(0, count - visible));
    const byte bar = grey(font.playpal, 44);
    for (int i = first; i < first + visible && i < count; ++i, y += kRow) {
        const bool at = i == choices.at, now = i == choices.current;
        if (at)
            V_UiFill(left + kPad - 4, y - 2, width - 2 * kPad + 8, kRow, bar);
        const int x = left + kPad + kMarker;
        if (at)
            font.draw(x - kMarker, y, ">", V_Tone::White);
        const std::string name = V_FitText(font, choices.names[static_cast<std::size_t>(i)],
                                           right - kPad - x - font.width(kNow) - 8);
        font.draw(x, y, name, at ? V_Tone::White : now ? V_Tone::Gold : V_Tone::Warn);
        if (now)
            font.draw(right - kPad - font.width(kNow), y, kNow, V_Tone::Grey);
    }
    // (More above or below: a mark at the list's edge.)
    const int listTop = top + kPad + kHead, listBottom = listTop + visible * kRow;
    if (first > 0)
        V_UiFill(screenW / 2 - 4, listTop - 4, 9, 1, edge);
    if (first + visible < count)
        V_UiFill(screenW / 2 - 4, listBottom - 1, 9, 1, edge);

    y = listBottom + 1;
    V_UiFill(left + kPad, y, width - 2 * kPad, 1, inner);
    y += 6;
    font.draw((screenW - font.width(hints)) / 2, y, hints, V_Tone::Grey);
}

} // namespace engine
