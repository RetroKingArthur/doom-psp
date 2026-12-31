// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_art.h"

#include "core/a_assets.h"
#include "core/doomdef.h"
#include "core/m_png.h"
#include "core/per_game.h"
#include "render/v_buttons.h"
#include "render/v_ui.h"
#include "render/v_video.h"
#include "sys/i_system.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace engine::art {

namespace {


// The sheet: each pixel its colour's number (0 clear), the colours listed
// once (a few dozen: matched to a palette at once).
int g_sheetWidth = 0;
std::vector<std::uint8_t> g_sheetPixels;
std::vector<std::array<std::uint8_t, 3>> g_sheetColours{{0, 0, 0}}; // (0: clear)
int g_sheetWhite = -1, g_sheetBlack = -1;                           // their numbers

// The colours as the palette last asked about has them (the launcher's
// changes with the game chosen; a game keeps one).
const byte* paletteColours(const byte* playpal)
{
    static byte palette[768];
    static std::vector<byte> mapped;
    static bool known = false;
    PER_GAME(palette, mapped, known);
    if (known && std::memcmp(palette, playpal, sizeof palette) == 0)
        return mapped.data();
    std::memcpy(palette, playpal, sizeof palette);
    known = true;
    mapped.assign(g_sheetColours.size(), 0);
    for (std::size_t i = 1; i < g_sheetColours.size(); ++i)
        mapped[i] = static_cast<byte>(V_NearestColour(playpal, g_sheetColours[i][0],
                                                      g_sheetColours[i][1], g_sheetColours[i][2]));
    return mapped.data();
}

// (Each of the sheet's pixels `scale` x `scale` of the frame's.)
template <typename Colour>
void draw(byte* frame, int x, int y, const Sprite& sprite, int columns, Colour colourOf,
          int scale = 1)
{
    const int width = std::min(sprite.width, columns);
    for (int row = 0; row < sprite.height * scale; ++row) {
        const int py = y + row;
        if (py < 0 || py >= SCREENHEIGHT)
            continue;
        const std::uint8_t* from = &g_sheetPixels[static_cast<std::size_t>(sprite.y + row / scale) *
                                                      static_cast<std::size_t>(g_sheetWidth) +
                                                  static_cast<std::size_t>(sprite.x)];
        for (int col = 0; col < width * scale; ++col) {
            const int px = x + col;
            if (from[col / scale] && px >= 0 && px < SCREENWIDTH)
                frame[py * SCREENPITCH + px] = colourOf(from[col / scale]);
        }
    }
}

// The same in the UI's units (render/v_ui).
template <typename Colour>
void drawUi(int x, int y, const Sprite& sprite, int columns, Colour colourOf)
{
    const int width = std::min(sprite.width, columns);
    for (int row = 0; row < sprite.height; ++row) {
        const std::uint8_t* from = &g_sheetPixels[static_cast<std::size_t>(sprite.y + row) *
                                                      static_cast<std::size_t>(g_sheetWidth) +
                                                  static_cast<std::size_t>(sprite.x)];
        for (int col = 0; col < width; ++col)
            if (from[col])
                V_UiPut(x + col, y + row, colourOf(from[col]));
    }
}

} // namespace

namespace {

// The sheet `png` holds, made the one drawn from; or why not ("" it was).
std::string_view use(const assets::Bytes& png)
{
    PngImage image;
    if (!png || !M_DecodePng(png.data, png.size, image))
        return "not a PNG this reads";
    for (const Sprite* s : sprites::all)
        if (s->x + s->width > image.width || s->y + s->height > image.height)
            return "smaller than art/ui.txt's layout";
    std::vector<std::array<std::uint8_t, 3>> colours{{0, 0, 0}}; // (0: clear)
    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height), 0);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const std::uint8_t* p = &image.rgba[i * 4];
        if (p[3] == 0)
            continue;
        const std::array<std::uint8_t, 3> rgb{p[0], p[1], p[2]};
        std::size_t at = 1;
        while (at < colours.size() && colours[at] != rgb)
            ++at;
        if (at == colours.size()) {
            if (at == 256)
                return "more than 255 colours";
            colours.push_back(rgb);
        }
        pixels[i] = static_cast<std::uint8_t>(at);
    }
    g_sheetWidth = image.width;
    g_sheetPixels = std::move(pixels);
    g_sheetColours = std::move(colours);
    g_sheetWhite = g_sheetBlack = -1;
    for (std::size_t i = 1; i < g_sheetColours.size(); ++i) {
        if (g_sheetColours[i] == std::array<std::uint8_t, 3>{255, 255, 255})
            g_sheetWhite = static_cast<int>(i);
        if (g_sheetColours[i] == std::array<std::uint8_t, 3>{0, 0, 0})
            g_sheetBlack = static_cast<int>(i);
    }
    return "";
}

} // namespace

void init()
{
    if (g_sheetWidth)
        return;
    // The player's own sheet (ART/ui.png) where there is one that fits;
    // else the one built in.
    std::vector<std::uint8_t> storage;
    bool replaced = false;
    const assets::Bytes png = assets::read("ui.png", storage, &replaced);
    if (replaced) {
        const std::string_view why = use(png);
        if (why.empty()) {
            I_Printf("art: %s used\n", assets::replacementPath("ui.png").c_str());
            return;
        }
        I_Printf("art: %s not used (%.*s): the built-in one\n",
                 assets::replacementPath("ui.png").c_str(), static_cast<int>(why.size()),
                 why.data());
    }
    const std::string_view why = use(assets::builtin("ui.png"));
    if (!why.empty())
        I_Error("art::init: the built-in art/ui.png: %.*s", static_cast<int>(why.size()),
                why.data());
}

void draw(byte* frame, int x, int y, const Sprite& sprite, const byte* playpal, const byte* remap,
          int columns)
{
    const byte* mapped = paletteColours(playpal);
    if (remap)
        draw(frame, x, y, sprite, columns, [&](std::uint8_t c) { return remap[mapped[c]]; });
    else
        draw(frame, x, y, sprite, columns, [&](std::uint8_t c) { return mapped[c]; });
}

void drawUi(int x, int y, const Sprite& sprite, const byte* playpal, const byte* remap, int columns)
{
    const byte* mapped = paletteColours(playpal);
    if (remap)
        drawUi(x, y, sprite, columns, [&](std::uint8_t c) { return remap[mapped[c]]; });
    else
        drawUi(x, y, sprite, columns, [&](std::uint8_t c) { return mapped[c]; });
}

void drawTinted(byte* frame, int x, int y, const Sprite& sprite, byte white, byte black, int scale)
{
    draw(
        frame, x, y, sprite, INT_MAX,
        [&](std::uint8_t c) { return static_cast<int>(c) == g_sheetBlack ? black : white; },
        std::max(1, scale));
}

} // namespace engine::art
