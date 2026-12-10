// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/loader.h"

#include "launcher/look.h"

#include "core/doomdef.h"
#include "core/m_argv.h"
#include "platform/Platform.h"
#include "render/v_video.h"
#include "sys/i_video.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>

namespace engine::launcher {

namespace {

// Its colours (the rest black).
enum Colour : std::uint8_t
{
    kBlack = 0,
    kWhite = 1,
    kGrey = 2,
    kDark = 3,
    kRed = 4,
};

// Its font: 5x7, the letters, digits and some marks ('X': a pixel).
struct Glyph
{
    char c;
    const char* rows[7];
};
constexpr Glyph kFont[] = {
    {'A', {".XXX.", "X...X", "X...X", "XXXXX", "X...X", "X...X", "X...X"}},
    {'B', {"XXXX.", "X...X", "X...X", "XXXX.", "X...X", "X...X", "XXXX."}},
    {'C', {".XXX.", "X...X", "X....", "X....", "X....", "X...X", ".XXX."}},
    {'D', {"XXXX.", "X...X", "X...X", "X...X", "X...X", "X...X", "XXXX."}},
    {'E', {"XXXXX", "X....", "X....", "XXXX.", "X....", "X....", "XXXXX"}},
    {'F', {"XXXXX", "X....", "X....", "XXXX.", "X....", "X....", "X...."}},
    {'G', {".XXX.", "X...X", "X....", "X.XXX", "X...X", "X...X", ".XXXX"}},
    {'H', {"X...X", "X...X", "X...X", "XXXXX", "X...X", "X...X", "X...X"}},
    {'I', {".XXX.", "..X..", "..X..", "..X..", "..X..", "..X..", ".XXX."}},
    {'J', {"..XXX", "...X.", "...X.", "...X.", "...X.", "X..X.", ".XX.."}},
    {'K', {"X...X", "X..X.", "X.X..", "XX...", "X.X..", "X..X.", "X...X"}},
    {'L', {"X....", "X....", "X....", "X....", "X....", "X....", "XXXXX"}},
    {'M', {"X...X", "XX.XX", "X.X.X", "X.X.X", "X...X", "X...X", "X...X"}},
    {'N', {"X...X", "X...X", "XX..X", "X.X.X", "X..XX", "X...X", "X...X"}},
    {'O', {".XXX.", "X...X", "X...X", "X...X", "X...X", "X...X", ".XXX."}},
    {'P', {"XXXX.", "X...X", "X...X", "XXXX.", "X....", "X....", "X...."}},
    {'Q', {".XXX.", "X...X", "X...X", "X...X", "X.X.X", "X..X.", ".XX.X"}},
    {'R', {"XXXX.", "X...X", "X...X", "XXXX.", "X.X..", "X..X.", "X...X"}},
    {'S', {".XXXX", "X....", "X....", ".XXX.", "....X", "....X", "XXXX."}},
    {'T', {"XXXXX", "..X..", "..X..", "..X..", "..X..", "..X..", "..X.."}},
    {'U', {"X...X", "X...X", "X...X", "X...X", "X...X", "X...X", ".XXX."}},
    {'V', {"X...X", "X...X", "X...X", "X...X", "X...X", ".X.X.", "..X.."}},
    {'W', {"X...X", "X...X", "X...X", "X.X.X", "X.X.X", "X.X.X", ".X.X."}},
    {'X', {"X...X", "X...X", ".X.X.", "..X..", ".X.X.", "X...X", "X...X"}},
    {'Y', {"X...X", "X...X", ".X.X.", "..X..", "..X..", "..X..", "..X.."}},
    {'Z', {"XXXXX", "....X", "...X.", "..X..", ".X...", "X....", "XXXXX"}},
    {'0', {".XXX.", "X...X", "X..XX", "X.X.X", "XX..X", "X...X", ".XXX."}},
    {'1', {"..X..", ".XX..", "..X..", "..X..", "..X..", "..X..", ".XXX."}},
    {'2', {".XXX.", "X...X", "....X", "...X.", "..X..", ".X...", "XXXXX"}},
    {'3', {"XXXX.", "....X", "....X", ".XXX.", "....X", "....X", "XXXX."}},
    {'4', {"...X.", "..XX.", ".X.X.", "X..X.", "XXXXX", "...X.", "...X."}},
    {'5', {"XXXXX", "X....", "XXXX.", "....X", "....X", "X...X", ".XXX."}},
    {'6', {"..XX.", ".X...", "X....", "XXXX.", "X...X", "X...X", ".XXX."}},
    {'7', {"XXXXX", "....X", "...X.", "..X..", ".X...", ".X...", ".X..."}},
    {'8', {".XXX.", "X...X", "X...X", ".XXX.", "X...X", "X...X", ".XXX."}},
    {'9', {".XXX.", "X...X", "X...X", ".XXXX", "....X", "...X.", ".XX.."}},
    {'.', {".....", ".....", ".....", ".....", ".....", "..X..", "..X.."}},
    {',', {".....", ".....", ".....", ".....", "..X..", "..X..", ".X..."}},
    {':', {".....", "..X..", "..X..", ".....", "..X..", "..X..", "....."}},
    {'-', {".....", ".....", ".....", ".XXX.", ".....", ".....", "....."}},
    {'/', {"....X", "....X", "...X.", "..X..", ".X...", "X....", "X...."}},
    {'(', {"...X.", "..X..", ".X...", ".X...", ".X...", "..X..", "...X."}},
    {')', {".X...", "..X..", "...X.", "...X.", "...X.", "..X..", ".X..."}},
    {'!', {"..X..", "..X..", "..X..", "..X..", "..X..", ".....", "..X.."}},
    {'\'', {"..X..", "..X..", ".....", ".....", ".....", ".....", "....."}},
    {'%', {"XX...", "XX..X", "...X.", "..X..", ".X...", "X..XX", "...XX"}},
};

constexpr int kAdvance = 6; // a glyph and a pixel's gap

const Glyph* glyphOf(char c)
{
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const Glyph& g : kFont)
        if (g.c == c)
            return &g;
    return nullptr;
}

void fill(int x, int y, int w, int h, std::uint8_t colour)
{
    for (int yy = std::max(0, y); yy < std::min(SCREENHEIGHT, y + h); ++yy)
        for (int xx = std::max(0, x); xx < std::min(SCREENWIDTH, x + w); ++xx)
            screens[0][yy * SCREENWIDTH + xx] = colour;
}

int textWidth(const std::string& text, int scale)
{
    return text.empty() ? 0 : static_cast<int>(text.size()) * kAdvance * scale - scale;
}

// The text, its middle at x.
void drawCentred(const std::string& text, int x, int y, int scale, std::uint8_t colour)
{
    x -= textWidth(text, scale) / 2;
    for (char c : text) {
        if (const Glyph* g = glyphOf(c))
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if (g->rows[row][col] == 'X')
                        fill(x + col * scale, y + row * scale, scale, scale, colour);
        x += kAdvance * scale;
    }
}

} // namespace

Loader& L_Loader()
{
    static Loader loader;
    return loader;
}

void Loader::start()
{
    if (started_)
        return;
    started_ = true;
    I_InitGraphics();
    if (look_) {
        I_SetPalette(look_->playpal.data());
        return;
    }
    byte palette[256 * 3] = {};
    const byte colours[][3] = {
        {0, 0, 0}, {232, 232, 232}, {128, 128, 128}, {44, 44, 44}, {200, 32, 24}};
    std::memcpy(palette, colours, sizeof(colours));
    I_SetPalette(palette);
}

void Loader::useGame(const std::string& iwad)
{
    if (look_ || iwad.empty())
        return;
    const Look& look = lookOf(iwad);
    if (!look.ok)
        return;
    look_ = &look;
    if (started_) {
        I_SetPalette(look.playpal.data());
        if (!shown_.empty())
            draw(shown_, 0, 0); // (at once in its look)
    }
}

void Loader::show(const std::string& what, int done, int total)
{
    const std::uint64_t now = platform::system().microseconds() / 1000;
    if (started_ && what == shown_ && now - drawnAt_ < 50)
        return;
    start();
    shown_ = what;
    drawnAt_ = now;
    draw(what, done, total);
}

void Loader::draw(const std::string& what, int done, int total)
{
    const int middle = SCREENWIDTH / 2;
    // The bar's colours, and where its words and count go.
    std::uint8_t barLight = kWhite, barDark = kDark, barBack = kBlack;
    int barTop = 132, countTop = 144;
    std::string count;
    if (total > 0)
        count = std::to_string(done) + " / " + std::to_string(total);
    else if (done > 0)
        count = std::to_string(done) + " FOUND";
    if (look_) {
        // The game's: its title picture dimmed, its font, its palette's
        // white and greys.
        const Look& look = *look_;
        drawBackground(look);
        barLight = look.whiteIndex;
        barDark = static_cast<std::uint8_t>(nearest(look.playpal, 90, 90, 90));
        barBack = static_cast<std::uint8_t>(nearest(look.playpal, 0, 0, 0));
        barTop = 150;
        countTop = 162;
        drawText(look, middle - textWidth(look, what) / 2, 136, what, look.white);
        if (!count.empty())
            drawText(look, middle - textWidth(look, count) / 2, countTop, count, look.grey);
        const std::string version = std::string("DOOM FOR PSP ") + DOOM_PSP_VERSION;
        drawText(look, middle - textWidth(look, version) / 2, 186, version, look.grey);
    } else {
        std::memset(screens[0], kBlack, static_cast<std::size_t>(SCREENWIDTH) * SCREENHEIGHT);
        drawCentred("DOOM FOR PSP", middle, 56, 3, kRed);
        drawCentred(DOOM_PSP_VERSION, middle, 84, 1, kGrey);
        drawCentred(what, middle, 118, 1, kWhite);
        if (!count.empty())
            drawCentred(count, middle, countTop, 1, kGrey);
    }

    // The bar: how far, or (no count) a block going to and fro.
    constexpr int kBarWidth = 200, kBarHeight = 6;
    const int left = middle - kBarWidth / 2;
    fill(left - 1, barTop - 1, kBarWidth + 2, kBarHeight + 2, barDark);
    fill(left, barTop, kBarWidth, kBarHeight, barBack);
    if (total > 0) {
        fill(left, barTop, kBarWidth * std::clamp(done, 0, total) / total, kBarHeight, barLight);
    } else {
        constexpr int kBlock = 36;
        const int span = kBarWidth - kBlock;
        const int step = static_cast<int>(drawnAt_ / 8 % static_cast<std::uint64_t>(span * 2));
        fill(left + (step < span ? step : span * 2 - step), barTop, kBlock, kBarHeight, barLight);
    }
    platform::video().present(screens[0]);

    // -loadershot N: this frame, the emulator's display captured.
    ++frames_;
    if (const int shot = M_ParmInt("-loadershot", 0); shot > 0 && frames_ == shot)
        platform::video().captureDisplay();
}

} // namespace engine::launcher
