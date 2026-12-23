// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_buttons.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "platform/Platform.h"
#include "render/v_sheet.h"
#include "render/v_video.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace engine {

int V_NearestColour(const byte* pal, int r, int g, int b)
{
    int best = 0;
    int bestDistance = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = pal[i * 3] - r;
        const int dg = pal[i * 3 + 1] - g;
        const int db = pal[i * 3 + 2] - b;
        const int distance = dr * dr + dg * dg + db * db;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

namespace {

// Each glyph's picture in the sprite sheet (art/ui.png, render/v_sheet),
// found once.
const Sprite& sprite(PadGlyph g, bool large)
{
    struct ButtonPictures
    {
        const Sprite* cross;
        const Sprite* circle;
        const Sprite* square;
        const Sprite* triangle;
        const Sprite* shoulder[2][2]; // [right][large]
        const Sprite* start;
        const Sprite* select;
        const Sprite* pad[6]; // up, down, left, right, left/right, up/down
    };
    static const ButtonPictures g_buttonPictures = [] {
        auto need = [](const char* name) {
            const Sprite* s = V_Sprite(name);
            if (!s)
                I_Error("V_DrawButton: art/ui.txt has no %s", name);
            return s;
        };
        ButtonPictures p{};
        p.cross = need("button.cross");
        p.circle = need("button.circle");
        p.square = need("button.square");
        p.triangle = need("button.triangle");
        p.shoulder[0][0] = need("shoulder.l.small");
        p.shoulder[0][1] = need("shoulder.l.large");
        p.shoulder[1][0] = need("shoulder.r.small");
        p.shoulder[1][1] = need("shoulder.r.large");
        p.start = need("key.start");
        p.select = need("key.select");
        const char* const pads[] = {"pad.up",    "pad.down",      "pad.left",
                                    "pad.right", "pad.leftright", "pad.updown"};
        for (int i = 0; i < 6; ++i)
            p.pad[i] = need(pads[i]);
        return p;
    }();
    switch (g) {
    case PadGlyph::Cross:
        return *g_buttonPictures.cross;
    case PadGlyph::Circle:
        return *g_buttonPictures.circle;
    case PadGlyph::Square:
        return *g_buttonPictures.square;
    case PadGlyph::Triangle:
        return *g_buttonPictures.triangle;
    case PadGlyph::L:
        return *g_buttonPictures.shoulder[0][large ? 1 : 0];
    case PadGlyph::R:
        return *g_buttonPictures.shoulder[1][large ? 1 : 0];
    case PadGlyph::Start:
        return *g_buttonPictures.start;
    case PadGlyph::Select:
        return *g_buttonPictures.select;
    case PadGlyph::Up:
        return *g_buttonPictures.pad[0];
    case PadGlyph::Down:
        return *g_buttonPictures.pad[1];
    case PadGlyph::Left:
        return *g_buttonPictures.pad[2];
    case PadGlyph::Right:
        return *g_buttonPictures.pad[3];
    case PadGlyph::LeftRight:
        return *g_buttonPictures.pad[4];
    case PadGlyph::UpDown:
        break;
    }
    return *g_buttonPictures.pad[5];
}

} // namespace

PadGlyph V_PadButtonGlyph(int index)
{
    return static_cast<PadGlyph>(static_cast<int>(PadGlyph::Up) + index);
}

PadGlyph V_ConfirmButton()
{
    return platform::input().confirmButton() == platform::ConfirmButton::South ? PadGlyph::Cross
                                                                               : PadGlyph::Circle;
}

PadGlyph V_BackButton()
{
    return V_ConfirmButton() == PadGlyph::Cross ? PadGlyph::Circle : PadGlyph::Cross;
}

int V_ButtonAdvance(char c, bool large)
{
    const auto g = static_cast<PadGlyph>(c);
    switch (g) {
    case PadGlyph::L:
    case PadGlyph::R:
        return sprite(g, large).width + 1;
    case PadGlyph::Start:
    case PadGlyph::Select:
        return sprite(g, large).width + 2;
    default:
        return kButtonHeight + 2; // the symbol, its shadow and a gap
    }
}

void V_DrawButton(int x, int y, char c, const byte* playpal, bool large)
{
    if (!V_IsButtonChar(c) || !playpal)
        return;
    const auto g = static_cast<PadGlyph>(c);
    const Sprite& s = sprite(g, large);
    // (The shoulder buttons stand taller than the text: as far above it as
    // below.)
    const int rise = (g == PadGlyph::L || g == PadGlyph::R) ? (s.height - kButtonHeight) / 2 : 0;
    V_DrawSprite(screens[0], x, y - rise, s, playpal, V_PatchRemap());
    V_MarkRect(std::max(0, x), std::max(0, y - 2), V_ButtonAdvance(c, large), kButtonHeight + 4);
}

void V_DrawClassicButton(int x, int y, char c, const byte* playpal)
{
    V_DrawButton(V_ClassicX(x), V_ClassicY(y), c, playpal);
}

int V_HintRank(char c)
{
    switch (static_cast<PadGlyph>(c)) {
    case PadGlyph::Up:
    case PadGlyph::Down:
    case PadGlyph::Left:
    case PadGlyph::Right:
    case PadGlyph::UpDown:
    case PadGlyph::LeftRight:
        return 0;
    case PadGlyph::Cross:
        return 1;
    case PadGlyph::Square:
        return 2;
    case PadGlyph::Triangle:
        return 3;
    case PadGlyph::Circle:
        return 4;
    default:
        return 5;
    }
}

std::string V_OrderHints(const std::string& hints)
{
    if (hints.empty() || !V_IsButtonChar(hints[0]))
        return hints;
    // Each hint: a button and the words after it, to the next button.
    std::vector<std::string> items;
    for (const char c : hints) {
        if (V_IsButtonChar(c))
            items.emplace_back();
        items.back() += c;
    }
    for (std::string& item : items)
        item.erase(item.find_last_not_of(' ') + 1);
    std::stable_sort(items.begin(), items.end(), [](const std::string& a, const std::string& b) {
        return V_HintRank(a[0]) < V_HintRank(b[0]);
    });
    const std::string gap = hints.find("    ") != std::string::npos ? "    " : "  ";
    std::string ordered;
    for (const std::string& item : items)
        ordered += (ordered.empty() ? "" : gap) + item;
    return ordered;
}

std::vector<V_PlacedHint> V_PlaceHints(const std::vector<V_Hint>& hints, const std::string& instead,
                                       int width,
                                       const std::function<int(const std::string&)>& measure)
{
    // (12 apart, down to 3 when the line is full; 8 before the right's)
    constexpr int kGap = 12, kMinGap = 3, kApart = 8;
    std::vector<V_Hint> shown;
    for (const V_Hint& h : hints)
        if (!h.action.empty())
            shown.push_back(h);
    std::stable_sort(shown.begin(), shown.end(), [](const V_Hint& a, const V_Hint& b) {
        return V_HintRank(V_ButtonChar(a.button)) < V_HintRank(V_ButtonChar(b.button));
    });
    // Each with the width it keeps (its wider word's).
    struct Item
    {
        std::string text;
        int width;
        bool off;
    };
    std::vector<Item> left, right;
    for (const V_Hint& h : shown) {
        const std::string glyph(1, V_ButtonChar(h.button));
        const std::string text = glyph + " " + h.action;
        const int width =
            std::max(measure(text), h.other.empty() ? 0 : measure(glyph + " " + h.other));
        (h.button == PadGlyph::Start || h.button == PadGlyph::Select ? right : left)
            .push_back({text, width, h.off});
    }
    // (START the rightmost)
    std::stable_sort(right.begin(), right.end(), [](const Item& a, const Item&) {
        return a.text[0] == V_ButtonChar(PadGlyph::Start);
    });
    int leftWidth = 0;
    for (const Item& item : left)
        leftWidth += item.width;
    const int gaps = std::max(0, static_cast<int>(left.size()) - 1);
    std::vector<V_PlacedHint> placed;
    int x = width - kHintEdge;
    if (!instead.empty()) {
        const int room = x - kHintEdge - leftWidth - gaps * kMinGap - kApart;
        const int w = std::min(measure(instead), std::max(0, room));
        x -= w;
        placed.push_back({x, w, instead, true});
        x -= kApart;
    }
    for (const Item& item : right) {
        x -= item.width;
        placed.push_back({x, item.width, item.text, false, item.off});
        x -= kApart;
    }
    // (x: where the right's begin, a gap before them)
    const int gap = gaps ? std::clamp((x - kHintEdge - leftWidth) / gaps, kMinGap, kGap) : 0;
    int at = kHintEdge;
    for (const Item& item : left) {
        const int room = std::max(0, x - at);
        placed.push_back({at, room, item.text, false, item.off});
        at += std::min(item.width, room) + gap;
    }
    return placed;
}

void V_TintTable(const byte* playpal, byte* table, int r, int g, int b)
{
    for (int i = 0; i < 256; ++i) {
        const int light = std::max({playpal[i * 3], playpal[i * 3 + 1], playpal[i * 3 + 2]});
        table[i] = static_cast<byte>(
            V_NearestColour(playpal, r * light / 255, g * light / 255, b * light / 255));
    }
}

void V_MakeTints(const byte* playpal, V_Tints& tints)
{
    V_TintTable(playpal, tints.white, 255, 255, 255);
    V_TintTable(playpal, tints.gold, 255, 200, 60);
    V_TintTable(playpal, tints.grey, 150, 150, 150);
}

} // namespace engine
