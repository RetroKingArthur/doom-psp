// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/look.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "launcher/wad_reader.h"
#include "render/v_video.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

namespace engine::launcher {

// ---------------------------------------------------------------------------
// A game's look: palette, colour map, title picture, font
// ---------------------------------------------------------------------------

int nearest(const std::vector<std::uint8_t>& pal, int r, int g, int b)
{
    int best = 0;
    int bestDist = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = pal[i * 3] - r, dg = pal[i * 3 + 1] - g, db = pal[i * 3 + 2] - b;
        const int dist = dr * dr + dg * dg + db * db;
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

// Each colour to its brightness in the given hue.
static void tint(const std::vector<std::uint8_t>& pal, std::uint8_t* table, int r, int g, int b)
{
    for (int i = 0; i < 256; ++i) {
        const int lum = std::max({pal[i * 3], pal[i * 3 + 1], pal[i * 3 + 2]});
        table[i] =
            static_cast<std::uint8_t>(nearest(pal, r * lum / 255, g * lum / 255, b * lum / 255));
    }
}

const Look& lookOf(const std::string& iwad)
{
    static std::map<std::string, std::unique_ptr<Look>> cache;
    PER_GAME(cache);
    auto& slot = cache[iwad];
    if (slot)
        return *slot;
    slot = std::make_unique<Look>();
    Look& look = *slot;
    if (iwad.empty())
        return look;
    WadReader wad(iwad);
    look.playpal = wad.read("PLAYPAL");
    look.colormap = wad.read("COLORMAP");
    look.picture = wad.read("TITLEPIC");
    if (look.picture.empty())
        look.picture = wad.read("INTERPIC"); // the BFG Edition's Doom has no TITLEPIC
    for (int c = 0; c < 64; ++c) {
        char name[9];
        std::snprintf(name, sizeof(name), "STCFN%.3d", c + 33);
        look.font[c] = wad.read(name);
    }
    look.ok = look.playpal.size() >= 768 && look.colormap.size() >= 34 * 256;
    if (look.ok) {
        tint(look.playpal, look.white, 255, 255, 255);
        tint(look.playpal, look.gold, 255, 200, 60);
        tint(look.playpal, look.grey, 150, 150, 150);
        look.whiteIndex = static_cast<std::uint8_t>(nearest(look.playpal, 255, 255, 255));
    }
    return look;
}

// ---------------------------------------------------------------------------
// Drawing into screens[0]
// ---------------------------------------------------------------------------

static std::int16_t s16(const std::uint8_t* p)
{
    return static_cast<std::int16_t>(p[0] | p[1] << 8);
}

// Draws a patch (column posts), clipped to the screen. False if the data
// is not a patch.
bool drawPatch(const std::vector<std::uint8_t>& patch, int x, int y, const std::uint8_t* translate)
{
    if (patch.size() < 8)
        return false;
    const int width = s16(&patch[0]);
    const int height = s16(&patch[2]);
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024 ||
        patch.size() < 8 + static_cast<std::size_t>(width) * 4)
        return false;
    x -= s16(&patch[4]);
    y -= s16(&patch[6]);
    byte* const screen = screens[0];
    for (int col = 0; col < width; ++col) {
        const int sx = x + col;
        std::uint32_t ofs = patch[8 + col * 4] | patch[9 + col * 4] << 8 |
                            patch[10 + col * 4] << 16 |
                            static_cast<std::uint32_t>(patch[11 + col * 4]) << 24;
        while (ofs + 2 < patch.size() && patch[ofs] != 0xff) {
            const int top = patch[ofs];
            const int length = patch[ofs + 1];
            if (ofs + 3 + length > patch.size())
                break;
            const std::uint8_t* src = &patch[ofs + 3];
            if (sx >= 0 && sx < SCREENWIDTH) {
                for (int i = 0; i < length; ++i) {
                    const int sy = y + top + i;
                    if (sy >= 0 && sy < SCREENHEIGHT)
                        screen[sy * SCREENWIDTH + sx] = translate ? translate[src[i]] : src[i];
                }
            }
            ofs += 4 + length;
        }
    }
    return true;
}

// The launcher's font: one game's, whatever game's look is shown (the
// letters would change shape between id's games and Freedoom); null until
// chosen (Launcher), and then a look's own.
const Look* g_fontLook = nullptr;

// Character c's glyph (33 + c), or null if there is none.
const std::vector<std::uint8_t>* glyph(const Look& look, int c)
{
    if (c < 0 || c >= 64)
        return nullptr;
    const Look& from = g_fontLook && g_fontLook->font[c].size() >= 8 ? *g_fontLook : look;
    return from.font[c].size() >= 8 ? &from.font[c] : nullptr;
}

int textWidth(const Look& look, const std::string& text)
{
    int w = 0;
    for (char ch : text) {
        if (V_IsButtonChar(ch)) {
            w += V_ButtonAdvance(ch);
            continue;
        }
        const auto* g = glyph(look, std::toupper(static_cast<unsigned char>(ch)) - 33);
        w += g ? s16(g->data()) : 4;
    }
    return w;
}

// Cut to fit `width` pixels, with "..." when shortened.
std::string fit(const Look& look, std::string text, int width)
{
    if (textWidth(look, text) <= width)
        return text;
    while (!text.empty() && textWidth(look, text + "...") > width)
        text.pop_back();
    return text + "...";
}

// A pad button, as text (v_buttons.h).
std::string button(PadGlyph g)
{
    return {V_ButtonChar(g)}; // (one character)
}

// The text, with the pad's buttons where it names them (v_buttons.h).
void drawText(const Look& look, int x, int y, const std::string& text, const std::uint8_t* color)
{
    for (char ch : text) {
        if (V_IsButtonChar(ch)) {
            V_DrawButton(x, y, ch, look.playpal.data());
            x += V_ButtonAdvance(ch);
            continue;
        }
        const auto* g = glyph(look, std::toupper(static_cast<unsigned char>(ch)) - 33);
        if (!g) {
            x += 4;
            continue;
        }
        drawPatch(*g, x, y, color);
        x += s16(g->data());
    }
}

void drawBackground(const Look& look)
{
    byte* const screen = screens[0];
    std::memset(screen, 0, SCREENWIDTH * SCREENHEIGHT);
    if (look.picture.size() == ORIGWIDTH * SCREENHEIGHT) {
        // A raw classic screen, centred (black beside it in widescreen).
        for (int y = 0; y < SCREENHEIGHT; ++y)
            std::memcpy(screen + y * SCREENWIDTH + WIDESCREENDELTA, &look.picture[y * ORIGWIDTH],
                        ORIGWIDTH);
    } else if (look.picture.size() >= 8) {
        // A patch, centred: of a widescreen one (2024 re-release), the middle.
        drawPatch(look.picture, (SCREENWIDTH - s16(&look.picture[0])) / 2, 0, nullptr);
    }
    // Dimmed evenly, so the text reads over it (colour map rows: 0 full
    // brightness, 31 darkest).
    const std::uint8_t* dim = &look.colormap[25 * 256];
    for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i)
        screen[i] = dim[screen[i]];
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_fontLook);

} // namespace engine::launcher
