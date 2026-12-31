// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/look.h"

#include "core/doomdef.h"
#include "launcher/games/gallery/png_read.h"
#include "launcher/games/wad_reader.h"
#include "render/v_tabs.h"
#include "render/v_ui.h"
#include "render/v_video.h"

#include <algorithm>
#include <cctype>
#include <cmath>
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

static std::map<std::string, std::unique_ptr<Look>> g_looks; // (by IWAD)
namespace {
void clearBackdrops();
} // namespace

void closeLooks()
{
    g_fontLook = nullptr;
    g_looks.clear();
    clearBackdrops();
}

const Look& lookOf(const std::string& iwad)
{
    auto& slot = g_looks[iwad];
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
        V_MakeTints(look.playpal.data(), look);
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
    // In the UI's units (render/v_ui): each pixel a scale x scale square.
    const V_UiRoom& ui = V_UiNow();
    const int s = ui.scale;
    byte* const screen = screens[0] + ui.top * SCREENPITCH + ui.left;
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
            if (sx >= 0 && sx < ui.width) {
                for (int i = 0; i < length; ++i) {
                    const int sy = y + top + i;
                    if (sy < 0 || sy >= ui.height)
                        continue;
                    const byte c = translate ? translate[src[i]] : src[i];
                    byte* at = screen + sy * s * SCREENPITCH + sx * s;
                    for (int row = 0; row < s; ++row, at += SCREENPITCH)
                        for (int k = 0; k < s; ++k)
                            at[k] = c;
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

FontHue fontHue(const Look& look)
{
    constexpr double kTurn = 3.14159265358979323846 / 180;
    double x = 0, y = 0, vivid = 0;
    int pixels = 0;
    for (int c = 'A' - 33; c <= 'Z' - 33; ++c) {
        const std::vector<std::uint8_t>* const letter = glyph(look, c);
        if (!letter)
            continue;
        const std::vector<std::uint8_t>& p = *letter;
        const std::size_t width = p[0] | static_cast<std::size_t>(p[1]) << 8;
        for (std::size_t column = 0; column < width && 12 + column * 4 <= p.size(); ++column) {
            const std::size_t entry = 8 + column * 4;
            std::size_t at = p[entry] | static_cast<std::size_t>(p[entry + 1]) << 8 |
                             static_cast<std::size_t>(p[entry + 2]) << 16 |
                             static_cast<std::size_t>(p[entry + 3]) << 24;
            while (at + 3 < p.size() && p[at] != 0xff && at + 3 + p[at + 1] < p.size()) {
                for (std::size_t i = 0; i < p[at + 1]; ++i) {
                    const std::uint8_t* const rgb =
                        &look.playpal[static_cast<std::size_t>(p[at + 3 + i]) * 3];
                    const double r = rgb[0] / 255.0, g = rgb[1] / 255.0, b = rgb[2] / 255.0;
                    const double most = std::max({r, g, b}), d = most - std::min({r, g, b});
                    ++pixels;
                    if (d <= 0)
                        continue;
                    const double hue = 60 * (most == r   ? (g - b) / d
                                             : most == g ? (b - r) / d + 2
                                                         : (r - g) / d + 4);
                    x += std::cos(hue * kTurn) * d;
                    y += std::sin(hue * kTurn) * d;
                    vivid += d;
                }
                at += 4 + static_cast<std::size_t>(p[at + 1]);
            }
        }
    }
    FontHue out;
    if (pixels == 0 || vivid / pixels < 0.055)
        return out;
    out.hue = std::atan2(y, x) / kTurn;
    out.saturation = std::min(0.88, 0.3 + vivid / pixels * 1.3);
    return out;
}

std::uint8_t FontHue::shade(const Look& look, double strength, double light) const
{
    const double s = saturation * strength, a = s * std::min(light, 1 - light);
    const auto channel = [&](double n) {
        const double k = std::fmod(n + hue / 30 + 12, 12);
        return static_cast<int>(
            std::lround(255 * (light - a * std::max(-1.0, std::min({k - 3, 9 - k, 1.0})))));
    };
    return static_cast<std::uint8_t>(nearest(look.playpal, channel(0), channel(8), channel(4)));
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

int artWidth(const std::vector<std::uint8_t>& picture)
{
    if (picture.size() == ORIGWIDTH * ORIGHEIGHT)
        return ORIGWIDTH;
    return picture.size() >= 8 ? std::max(0, static_cast<int>(s16(&picture[0]))) : 0;
}

namespace {

// A picture's pixels (a raw classic screen, or a patch: what it leaves
// clear in `clear`), `width` x `height`; false if it is neither.
bool pictureIndices(const std::vector<std::uint8_t>& picture, std::uint8_t clear, int& width,
                    int& height, std::vector<std::uint8_t>& out)
{
    if (picture.size() == ORIGWIDTH * ORIGHEIGHT) {
        width = ORIGWIDTH;
        height = ORIGHEIGHT;
        out = picture;
        return true;
    }
    if (picture.size() < 8)
        return false;
    width = s16(&picture[0]);
    height = s16(&picture[2]);
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024 ||
        picture.size() < 8 + static_cast<std::size_t>(width) * 4)
        return false;
    out.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), clear);
    for (int col = 0; col < width; ++col) {
        std::size_t at = picture[8 + col * 4] | picture[9 + col * 4] << 8 |
                         picture[10 + col * 4] << 16 |
                         static_cast<std::size_t>(picture[11 + col * 4]) << 24;
        while (at + 2 < picture.size() && picture[at] != 0xff) {
            const int top = picture[at], length = picture[at + 1];
            if (at + 3 + static_cast<std::size_t>(length) > picture.size())
                break;
            for (int i = 0; i < length && top + i < height; ++i)
                out[static_cast<std::size_t>((top + i) * width + col)] = picture[at + 3 + i];
            at += 4 + static_cast<std::size_t>(length);
        }
    }
    return true;
}

// The background's picture as drawn: filling the room's width between the
// frame's lines in its own shape, what is past them cut evenly (a
// widescreen one, 200 high, at its own size: as tall as the room between
// them); in the frame's own pixels, each the nearest of the picture's (no
// colours to look for: quick), dimmed as the background is. Each one's
// made once and kept while the frame stays the same size.
struct Backdrop
{
    int left = 0, top = 0, width = 0, height = 0; // in the frame's pixels
    std::vector<std::uint8_t> pixels;
};
std::map<const std::vector<std::uint8_t>*, Backdrop> g_backdrops; // (by picture)
int g_backdropsWidth = -1, g_backdropsHeight = -1;                // (the frame's they are for)

void clearBackdrops()
{
    g_backdrops.clear();
}

const Backdrop& backdrop(const Look& look, const std::vector<std::uint8_t>& art)
{
    if (g_backdropsWidth != SCREENWIDTH || g_backdropsHeight != SCREENHEIGHT) {
        g_backdrops.clear();
        g_backdropsWidth = SCREENWIDTH;
        g_backdropsHeight = SCREENHEIGHT;
    }
    if (const auto found = g_backdrops.find(&art); found != g_backdrops.end())
        return found->second;
    Backdrop& b = g_backdrops[&art];
    const V_UiRoom& ui = V_UiNow();
    b.left = ui.left;
    b.top = ui.top; // (the whole screen: no bands, the tabs and hints over it)
    b.width = ui.width * ui.scale;
    b.height = ui.height * ui.scale;
    int pw = 0, ph = 0;
    std::vector<std::uint8_t> from;
    if (b.width <= 0 || b.height <= 0 || look.colormap.size() < 26 * 256 ||
        !pictureIndices(art, 0, pw, ph, from))
        return b;
    // Its scale: enough to cover the room (within a hair of a whole number,
    // that: a widescreen one at 1 or 2, sharp).
    double k = std::max(static_cast<double>(b.width) / pw, static_cast<double>(b.height) / ph);
    if (const double whole = std::round(k); whole >= 1 && std::abs(k - whole) < 0.02 * whole)
        k = whole;
    const double offX = (pw * k - b.width) / 2, offY = (ph * k - b.height) / 2;
    std::vector<int> column(static_cast<std::size_t>(b.width));
    for (int x = 0; x < b.width; ++x)
        column[static_cast<std::size_t>(x)] =
            std::clamp(static_cast<int>((x + 0.5 + offX) / k), 0, pw - 1);
    const std::uint8_t* dim = &look.colormap[25 * 256];
    b.pixels.resize(static_cast<std::size_t>(b.width) * static_cast<std::size_t>(b.height));
    for (int y = 0; y < b.height; ++y) {
        const int sy = std::clamp(static_cast<int>((y + 0.5 + offY) / k), 0, ph - 1);
        const std::uint8_t* row = &from[static_cast<std::size_t>(sy * pw)];
        std::uint8_t* out = &b.pixels[static_cast<std::size_t>(y * b.width)];
        for (int x = 0; x < b.width; ++x)
            out[x] = dim[row[column[static_cast<std::size_t>(x)]]];
    }
    return b;
}

} // namespace

void drawBackground(const Look& look, const std::vector<std::uint8_t>* art)
{
    byte* const screen = screens[0];
    const Backdrop& b = backdrop(look, art ? *art : look.picture);
    if (b.pixels.empty()) {
        // (Not a picture this draws: as Doom's own screen, centred.)
        byte* const screen = screens[0];
        std::memset(screen, 0, SCREENPITCH * SCREENHEIGHT);
        if (look.picture.size() == ORIGWIDTH * ORIGHEIGHT) {
            // A raw classic screen, centred (black round it in a wider or
            // taller room).
            const int left = (V_UiWidth() - ORIGWIDTH) / 2, top = (V_UiHeight() - ORIGHEIGHT) / 2;
            for (int y = 0; y < ORIGHEIGHT; ++y)
                for (int x = 0; x < ORIGWIDTH; ++x)
                    V_UiPut(left + x, top + y, look.picture[y * ORIGWIDTH + x]);
        } else if (look.picture.size() >= 8) {
            // A patch, centred: of a widescreen one (2024 re-release), the
            // middle; a PNG's (pngPicture), the room's height.
            drawPatch(look.picture, (V_UiWidth() - s16(&look.picture[0])) / 2,
                      (V_UiHeight() - s16(&look.picture[2])) / 2, nullptr);
        }
        // Dimmed evenly, so the text reads over it (colour map rows: 0 full
        // brightness, 31 darkest).
        const std::uint8_t* dim = &look.colormap[25 * 256];
        for (int i = 0; i < SCREENPITCH * SCREENHEIGHT; ++i)
            screen[i] = dim[screen[i]];
    } else {
        // Black round it, dimmed as the picture already is.
        std::memset(screen, look.colormap.size() >= 26 * 256 ? look.colormap[25 * 256] : 0,
                    static_cast<std::size_t>(SCREENPITCH) * SCREENHEIGHT);
        for (int y = 0; y < b.height; ++y)
            std::memcpy(screen + (b.top + y) * SCREENPITCH + b.left,
                        &b.pixels[static_cast<std::size_t>(y * b.width)],
                        static_cast<std::size_t>(b.width));
    }
}

std::vector<std::uint8_t> pngPicture(const std::string& path, const Look& look, int width)
{
    const int height = V_UiHeight();
    if (look.playpal.size() < 768 || width <= 0 || width > 1024)
        return {};
    std::vector<std::uint32_t> rgba(static_cast<std::size_t>(width) * height, 0);
    if (!ReadPng(path, width, height, width, rgba.data()))
        return {};
    // A patch: a post a column, the whole height (each colour matched once:
    // 5 bits a channel).
    std::vector<std::int16_t> matched(32768, -1);
    std::vector<std::uint8_t> patch(8 + static_cast<std::size_t>(width) * (4 + height + 5));
    const auto put16 = [&patch](std::size_t at, int v) {
        patch[at] = static_cast<std::uint8_t>(v & 0xff);
        patch[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xff);
    };
    put16(0, width);
    put16(2, height);
    std::size_t at = 8 + static_cast<std::size_t>(width) * 4;
    for (int x = 0; x < width; ++x) {
        const std::size_t offset = 8 + static_cast<std::size_t>(x) * 4;
        for (int b = 0; b < 4; ++b)
            patch[offset + b] = static_cast<std::uint8_t>((at >> (8 * b)) & 0xff);
        patch[at++] = 0; // its top
        patch[at++] = static_cast<std::uint8_t>(height);
        patch[at++] = 0; // (padding)
        for (int y = 0; y < height; ++y) {
            const std::uint32_t p = rgba[static_cast<std::size_t>(y) * width + x];
            const int r = static_cast<int>(p & 0xff), g = static_cast<int>((p >> 8) & 0xff),
                      bl = static_cast<int>((p >> 16) & 0xff);
            const int key = (r >> 3) << 10 | (g >> 3) << 5 | (bl >> 3);
            std::int16_t& c = matched[static_cast<std::size_t>(key)];
            if (c < 0)
                c = static_cast<std::int16_t>(nearest(look.playpal, r, g, bl));
            patch[at++] = static_cast<std::uint8_t>(c);
        }
        patch[at++] = 0; // (padding)
        patch[at++] = 0xff;
    }
    patch.resize(at);
    return patch;
}

} // namespace engine::launcher
