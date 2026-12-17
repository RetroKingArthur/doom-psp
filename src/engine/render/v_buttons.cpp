// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_buttons.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "platform/Platform.h"
#include "render/v_video.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace engine {

namespace {

// The colours, as palette indices (before V_PatchRemap).
struct Colours
{
    byte blue, red, pink, green; // Cross, Circle, Square, Triangle
    byte shadow;                 // under the symbols, as the font's
    byte white;
    byte plastic, plasticLight, plasticDark; // the shoulder, Start and Select buttons
    byte pad;                                // the d-pad's arms not meant
};

int nearest(const byte* pal, int r, int g, int b)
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

// For the palette last asked about (the launcher changes it with the game
// chosen; a game keeps one).
const Colours& coloursFor(const byte* pal)
{
    static Colours colours;
    static byte palette[768];
    static bool known = false;
    PER_GAME(colours, palette, known);
    if (known && std::memcmp(palette, pal, sizeof(palette)) == 0)
        return colours;
    std::memcpy(palette, pal, sizeof(palette));
    known = true;
    auto index = [&](int r, int g, int b) { return static_cast<byte>(nearest(pal, r, g, b)); };
    // The PlayStation's own: a blue cross, a red circle, a pink square, a
    // green triangle.
    colours.blue = index(100, 150, 255);
    colours.red = index(255, 102, 102);
    colours.pink = index(230, 130, 200);
    colours.green = index(60, 200, 140);
    colours.shadow = index(0, 0, 0);
    colours.white = index(255, 255, 255);
    colours.plastic = index(85, 85, 85);
    colours.plasticLight = index(150, 150, 150);
    colours.plasticDark = index(35, 35, 35);
    colours.pad = index(50, 50, 50);
    return colours;
}

void plot(int x, int y, byte colour)
{
    if (x >= 0 && x < SCREENWIDTH && y >= 0 && y < SCREENHEIGHT)
        screens[0][y * SCREENWIDTH + x] = V_PatchRemap()[colour];
}

// A 7x7 picture: 'X' in `colour`, with a shadow a pixel down and right.
void drawSymbol(int x, int y, const char* const rows[kButtonHeight], byte colour, byte shadow)
{
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 0; r < kButtonHeight; ++r)
            for (int c = 0; c < kButtonHeight; ++c)
                if (rows[r][c] == 'X')
                    plot(x + c + 1 - pass, y + r + 1 - pass, pass ? colour : shadow);
}

// The d-pad: a cross of arms, those in `lit` white (bits: up, down, left,
// right).
void drawPad(int x, int y, unsigned lit, const Colours& k)
{
    for (int pass = 0; pass < 2; ++pass)
        for (int r = 0; r < kButtonHeight; ++r)
            for (int c = 0; c < kButtonHeight; ++c) {
                const bool across = r >= 2 && r <= 4;
                const bool along = c >= 2 && c <= 4;
                if (!across && !along)
                    continue;
                unsigned arm = 0;
                if (r < 2)
                    arm = 1;
                else if (r > 4)
                    arm = 2;
                else if (c < 2)
                    arm = 4;
                else if (c > 4)
                    arm = 8;
                const byte colour = (arm & lit) ? k.white : k.pad;
                plot(x + c + 1 - pass, y + r + 1 - pass, pass ? colour : k.shadow);
            }
}

// The letters on the shoulder buttons, small (4x5) and large (5x7).
const char* const kSmallL[] = {"X...", "X...", "X...", "X...", "XXXX"};
const char* const kSmallR[] = {"XXX.", "X..X", "XXX.", "X.X.", "X..X"};
const char* const kLargeL[] = {"X....", "X....", "X....", "X....", "X....", "X....", "XXXXX"};
const char* const kLargeR[] = {"XXXX.", "X...X", "X...X", "XXXX.", "X.X..", "X..X.", "X...X"};

struct Shoulder
{
    int width, height, radius, rise; // rise: how far above the text's top
    int letterWidth, letterHeight;
};
constexpr Shoulder kSmall{11, 9, 3, 1, 4, 5};
constexpr Shoulder kLarge{18, 11, 6, 2, 5, 7};

// A shoulder button: grey plastic, its outer top corner rounded the way the
// console's are (top-left for L, top-right for R), lit along the top and
// the rounded side, shadowed below, its letter in white.
void drawShoulder(int x, int y, bool left, bool large, const Colours& k)
{
    const Shoulder& s = large ? kLarge : kSmall;
    const int top = y - s.rise;
    const auto radius = static_cast<float>(s.radius);
    for (int row = 0; row < s.height; ++row) {
        // How far the rounded corner cuts into this row.
        int cut = 0;
        if (row < s.radius) {
            const float dy = radius - (static_cast<float>(row) + 0.5f);
            cut = static_cast<int>(
                std::lround(radius - std::sqrt(std::max(0.0f, radius * radius - dy * dy))));
        }
        // The other corners: a pixel off.
        const bool topOrBottom = row == 0 || row == s.height - 1;
        const int from = left ? cut : (topOrBottom ? 1 : 0);
        const int to = left ? s.width - (topOrBottom ? 1 : 0) : s.width - cut;
        for (int col = from; col < to; ++col) {
            const bool outerSide = left ? col == from : col == to - 1;
            byte colour = k.plastic;
            if (row == s.height - 1)
                colour = k.plasticDark;
            else if (row == 0 || outerSide)
                colour = k.plasticLight;
            plot(x + col, top + row, colour);
        }
    }
    const char* const* letter = large ? (left ? kLargeL : kLargeR) : (left ? kSmallL : kSmallR);
    // Centred, a pixel towards the square side (the rounded one is busier).
    const int lx = x + (s.width - s.letterWidth) / 2 + (left ? 1 : 0);
    const int ly = top + (s.height - s.letterHeight) / 2;
    for (int r = 0; r < s.letterHeight; ++r)
        for (int c = 0; c < s.letterWidth; ++c)
            if (letter[r][c] == 'X')
                plot(lx + c, ly + r, k.white);
}

// Start and Select: small grey keys with their names on them, as PSP
// games show them (a tiny 3x5 font, the letters they need).
const char* tinyLetter(char c)
{
    switch (c) {
    case 'S':
        return "XXXX..XXX..XXXX";
    case 'T':
        return "XXX.X..X..X..X.";
    case 'A':
        return ".X.X.XXXXX.XX.X";
    case 'R':
        return "XX.X.XXX.X.XX.X";
    case 'E':
        return "XXXX..XX.X..XXX";
    case 'L':
        return "X..X..X..X..XXX";
    case 'C':
        return "XXXX..X..X..XXX";
    default:
        return "...............";
    }
}

const char* keyName(PadGlyph g)
{
    return g == PadGlyph::Start ? "START" : "SELECT";
}

int keyWidth(PadGlyph g)
{
    return static_cast<int>(std::strlen(keyName(g))) * 4 + 3;
}

void drawKey(int x, int y, PadGlyph g, const Colours& k)
{
    const int width = keyWidth(g);
    for (int row = 0; row < kButtonHeight; ++row)
        for (int col = 0; col < width; ++col) {
            const bool corner =
                (row == 0 || row == kButtonHeight - 1) && (col == 0 || col == width - 1);
            if (corner)
                continue;
            byte colour = k.plastic;
            if (row == 0)
                colour = k.plasticLight;
            else if (row == kButtonHeight - 1)
                colour = k.plasticDark;
            plot(x + col, y + row, colour);
        }
    int lx = x + 2;
    for (const char* c = keyName(g); *c; ++c, lx += 4) {
        const char* bits = tinyLetter(*c);
        for (int r = 0; r < 5; ++r)
            for (int col = 0; col < 3; ++col)
                if (bits[r * 3 + col] == 'X')
                    plot(lx + col, y + 1 + r, k.white);
    }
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
    switch (static_cast<PadGlyph>(c)) {
    case PadGlyph::L:
    case PadGlyph::R:
        return (large ? kLarge.width : kSmall.width) + 1;
    case PadGlyph::Start:
    case PadGlyph::Select:
        return keyWidth(static_cast<PadGlyph>(c)) + 2;
    default:
        return kButtonHeight + 2; // the symbol, its shadow and a gap
    }
}

void V_DrawButton(int x, int y, char c, const byte* playpal, bool large)
{
    if (!V_IsButtonChar(c) || !playpal)
        return;
    const Colours& k = coloursFor(playpal);
    static const char* const kCross[] = {"X.....X", "XX...XX", ".XX.XX.", "..XXX..",
                                         ".XX.XX.", "XX...XX", "X.....X"};
    static const char* const kCircle[] = {"..XXX..", ".X...X.", "X.....X", "X.....X",
                                          "X.....X", ".X...X.", "..XXX.."};
    static const char* const kSquare[] = {"XXXXXXX", "X.....X", "X.....X", "X.....X",
                                          "X.....X", "X.....X", "XXXXXXX"};
    static const char* const kTriangle[] = {"...X...", "..X.X..", "..X.X..", ".X...X.",
                                            ".X...X.", "X.....X", "XXXXXXX"};
    switch (static_cast<PadGlyph>(c)) {
    case PadGlyph::Cross:
        drawSymbol(x, y, kCross, k.blue, k.shadow);
        break;
    case PadGlyph::Circle:
        drawSymbol(x, y, kCircle, k.red, k.shadow);
        break;
    case PadGlyph::Square:
        drawSymbol(x, y, kSquare, k.pink, k.shadow);
        break;
    case PadGlyph::Triangle:
        drawSymbol(x, y, kTriangle, k.green, k.shadow);
        break;
    case PadGlyph::L:
    case PadGlyph::R:
        drawShoulder(x, y, static_cast<PadGlyph>(c) == PadGlyph::L, large, k);
        break;
    case PadGlyph::Start:
    case PadGlyph::Select:
        drawKey(x, y, static_cast<PadGlyph>(c), k);
        break;
    case PadGlyph::Up:
        drawPad(x, y, 1, k);
        break;
    case PadGlyph::Down:
        drawPad(x, y, 2, k);
        break;
    case PadGlyph::Left:
        drawPad(x, y, 4, k);
        break;
    case PadGlyph::Right:
        drawPad(x, y, 8, k);
        break;
    case PadGlyph::LeftRight:
        drawPad(x, y, 4 | 8, k);
        break;
    case PadGlyph::UpDown:
        drawPad(x, y, 1 | 2, k);
        break;
    }
    V_MarkRect(std::max(0, x), std::max(0, y - 2), V_ButtonAdvance(c, large), kButtonHeight + 4);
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

void V_DrawTabBar(int y, const std::vector<std::string>& titles, int current, const byte* playpal,
                  const std::function<int(const std::string&)>& measure,
                  const std::function<void(int x, const std::string&, bool shown)>& draw)
{
    constexpr int kGap = 12;
    const int count = static_cast<int>(titles.size());
    if (current < 0 || current >= count)
        return;
    auto width = [&](int i) { return measure(titles[static_cast<std::size_t>(i)]); };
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
        const int titleWidth = width(i);
        draw(x, titles[static_cast<std::size_t>(i)], i == current);
        if (i == current)
            for (int ux = x; ux < x + titleWidth; ++ux)
                plot(ux, y + 9, coloursFor(playpal).white);
        x += titleWidth + kGap;
    }
    if (count > 1) {
        V_DrawButton(kHintEdge, y, V_ButtonChar(PadGlyph::L), playpal, true);
        V_DrawButton(SCREENWIDTH - kHintEdge - shoulder, y, V_ButtonChar(PadGlyph::R), playpal,
                     true);
    }
}

void V_DrawSeparator(int y, const byte* playpal)
{
    const byte colour = coloursFor(playpal).plastic;
    for (int x = 0; x < SCREENWIDTH; ++x)
        plot(x, y, colour);
}

void V_TintTable(const byte* playpal, byte* table, int r, int g, int b)
{
    for (int i = 0; i < 256; ++i) {
        const int light = std::max({playpal[i * 3], playpal[i * 3 + 1], playpal[i * 3 + 2]});
        table[i] =
            static_cast<byte>(nearest(playpal, r * light / 255, g * light / 255, b * light / 255));
    }
}

void V_MakeTints(const byte* playpal, V_Tints& tints)
{
    V_TintTable(playpal, tints.white, 255, 255, 255);
    V_TintTable(playpal, tints.gold, 255, 200, 60);
    V_TintTable(playpal, tints.grey, 150, 150, 150);
}

} // namespace engine
