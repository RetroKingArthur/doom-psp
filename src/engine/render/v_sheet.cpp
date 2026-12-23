// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_sheet.h"

#include "core/doomdef.h"
#include "core/m_png.h"
#include "core/per_game.h"
#include "render/v_buttons.h"
#include "render/v_video.h"
#include "sys/i_system.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace engine {

namespace {

// art/ui.png and art/ui.txt, as built in (cmake/EmbedFile.cmake).
#include "ui_png.inc"
#include "ui_txt.inc"

struct Named
{
    std::string name;
    Sprite sprite;
};

// The sheet: each pixel its colour's number (0 clear), the colours listed
// once (a few dozen: matched to a palette at once).
int g_sheetWidth = 0;
std::vector<std::uint8_t> g_sheetPixels;
std::vector<std::array<std::uint8_t, 3>> g_sheetColours{{0, 0, 0}}; // (0: clear)
int g_sheetWhite = -1, g_sheetBlack = -1;                           // their numbers
std::vector<Named> g_sheetNames;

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

template <typename Colour>
void draw(byte* frame, int x, int y, const Sprite& sprite, int columns, Colour colourOf)
{
    const int width = std::min(sprite.width, columns);
    for (int row = 0; row < sprite.height; ++row) {
        const int py = y + row;
        if (py < 0 || py >= SCREENHEIGHT)
            continue;
        const std::uint8_t* from = &g_sheetPixels[static_cast<std::size_t>(sprite.y + row) *
                                                      static_cast<std::size_t>(g_sheetWidth) +
                                                  static_cast<std::size_t>(sprite.x)];
        for (int col = 0; col < width; ++col) {
            const int px = x + col;
            if (from[col] && px >= 0 && px < SCREENWIDTH)
                frame[py * SCREENPITCH + px] = colourOf(from[col]);
        }
    }
}

} // namespace

void V_InitSheet()
{
    if (!g_sheetNames.empty())
        return;
    PngImage image;
    if (!M_DecodePng(ui_png, ui_png_size, image))
        I_Error("V_InitSheet: the built-in art (art/ui.png) did not read");
    g_sheetWidth = image.width;
    g_sheetPixels.assign(
        static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height), 0);
    for (std::size_t i = 0; i < g_sheetPixels.size(); ++i) {
        const std::uint8_t* p = &image.rgba[i * 4];
        if (p[3] == 0)
            continue;
        const std::array<std::uint8_t, 3> rgb{p[0], p[1], p[2]};
        std::size_t at = 1;
        while (at < g_sheetColours.size() && g_sheetColours[at] != rgb)
            ++at;
        if (at == g_sheetColours.size()) {
            if (at == 256)
                I_Error("V_InitSheet: art/ui.png has more than 255 colours");
            g_sheetColours.push_back(rgb);
        }
        g_sheetPixels[i] = static_cast<std::uint8_t>(at);
    }
    for (std::size_t i = 1; i < g_sheetColours.size(); ++i) {
        if (g_sheetColours[i] == std::array<std::uint8_t, 3>{255, 255, 255})
            g_sheetWhite = static_cast<int>(i);
        if (g_sheetColours[i] == std::array<std::uint8_t, 3>{0, 0, 0})
            g_sheetBlack = static_cast<int>(i);
    }
    std::istringstream lines(std::string(reinterpret_cast<const char*>(ui_txt), ui_txt_size));
    Named named;
    while (lines >> named.name >> named.sprite.x >> named.sprite.y >> named.sprite.width >>
           named.sprite.height) {
        const Sprite& s = named.sprite;
        if (s.x < 0 || s.y < 0 || s.width <= 0 || s.height <= 0 || s.x + s.width > image.width ||
            s.y + s.height > image.height)
            I_Error("V_InitSheet: art/ui.txt's %s is outside art/ui.png", named.name.c_str());
        g_sheetNames.push_back(named);
    }
}

const Sprite* V_Sprite(std::string_view name)
{
    for (const Named& n : g_sheetNames)
        if (n.name == name)
            return &n.sprite;
    return nullptr;
}

void V_DrawSprite(byte* frame, int x, int y, const Sprite& sprite, const byte* playpal,
                  const byte* remap, int columns)
{
    const byte* mapped = paletteColours(playpal);
    if (remap)
        draw(frame, x, y, sprite, columns, [&](std::uint8_t c) { return remap[mapped[c]]; });
    else
        draw(frame, x, y, sprite, columns, [&](std::uint8_t c) { return mapped[c]; });
}

void V_DrawSpriteTinted(byte* frame, int x, int y, const Sprite& sprite, byte white, byte black)
{
    draw(frame, x, y, sprite, INT_MAX,
         [&](std::uint8_t c) { return static_cast<int>(c) == g_sheetBlack ? black : white; });
}

} // namespace engine
