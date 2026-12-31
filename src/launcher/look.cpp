// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/look.h"

#include "core/doomdef.h"
#include "launcher/gallery/png_read.h"
#include "launcher/wad_reader.h"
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

void closeLooks()
{
    g_fontLook = nullptr;
    g_looks.clear();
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
// frame's lines in its own shape, what is past them (its top and bottom)
// cut; scaled in the frame's own pixels (on the Vita, to its 960 across)
// and smoothed, each pixel the palette's nearest to what it covers. Made
// again only as the picture or the frame changes.
struct Backdrop
{
    const std::vector<std::uint8_t>* picture = nullptr;
    const std::uint8_t* palette = nullptr;
    int left = 0, top = 0, width = 0, height = 0; // in the frame's pixels
    std::vector<std::uint8_t> pixels;
};
Backdrop g_backdrop;

const Backdrop& backdrop(const Look& look)
{
    const V_UiRoom& ui = V_UiNow();
    const int s = ui.scale;
    const int left = ui.left, top = ui.top + (V_TopTabLineY() + 1) * s;
    const int width = ui.width * s, height = (V_BottomLineY() - V_TopTabLineY() - 1) * s;
    Backdrop& b = g_backdrop;
    if (b.picture == &look.picture && b.palette == look.playpal.data() && b.left == left &&
        b.top == top && b.width == width && b.height == height)
        return b;
    b.picture = &look.picture;
    b.palette = look.playpal.data();
    b.left = left;
    b.top = top;
    b.width = width;
    b.height = height;
    b.pixels.clear();
    int pw = 0, ph = 0;
    std::vector<std::uint8_t> from;
    const auto black = static_cast<std::uint8_t>(nearest(look.playpal, 0, 0, 0));
    if (width <= 0 || height <= 0 || look.playpal.size() < 768 ||
        !pictureIndices(look.picture, black, pw, ph, from))
        return b;
    // (As wide as the room, or as tall as the room's between the lines if
    // it is wider than that: what is over, cut evenly.)
    const double k = std::max(static_cast<double>(width) / pw, static_cast<double>(height) / ph);
    const double offX = (pw * k - width) / 2, offY = (ph * k - height) / 2;
    const std::uint8_t* pal = look.playpal.data();
    std::vector<std::int16_t> matched(32768, -1);
    b.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (int y = 0; y < height; ++y) {
        const double v = std::clamp((y + 0.5 + offY) / k - 0.5, 0.0, ph - 1.0);
        const int y0 = static_cast<int>(v), y1 = std::min(y0 + 1, ph - 1);
        const double fy = v - y0;
        for (int x = 0; x < width; ++x) {
            const double u = std::clamp((x + 0.5 + offX) / k - 0.5, 0.0, pw - 1.0);
            const int x0 = static_cast<int>(u), x1 = std::min(x0 + 1, pw - 1);
            const double fx = u - x0;
            const std::uint8_t* c00 = &pal[from[static_cast<std::size_t>(y0 * pw + x0)] * 3];
            const std::uint8_t* c10 = &pal[from[static_cast<std::size_t>(y0 * pw + x1)] * 3];
            const std::uint8_t* c01 = &pal[from[static_cast<std::size_t>(y1 * pw + x0)] * 3];
            const std::uint8_t* c11 = &pal[from[static_cast<std::size_t>(y1 * pw + x1)] * 3];
            int rgb[3];
            for (int i = 0; i < 3; ++i)
                rgb[i] = static_cast<int>(std::lround((c00[i] * (1 - fx) + c10[i] * fx) * (1 - fy) +
                                                      (c01[i] * (1 - fx) + c11[i] * fx) * fy));
            std::int16_t& c = matched[static_cast<std::size_t>((rgb[0] >> 3) << 10 |
                                                               (rgb[1] >> 3) << 5 | (rgb[2] >> 3))];
            if (c < 0)
                c = static_cast<std::int16_t>(nearest(look.playpal, rgb[0], rgb[1], rgb[2]));
            b.pixels[static_cast<std::size_t>(y * width + x)] = static_cast<std::uint8_t>(c);
        }
    }
    return b;
}

} // namespace

void drawBackground(const Look& look)
{
    byte* const screen = screens[0];
    std::memset(screen, 0, SCREENPITCH * SCREENHEIGHT);
    // The game's picture between the frame's lines, as wide as the room.
    const Backdrop& b = backdrop(look);
    if (!b.pixels.empty())
        for (int y = 0; y < b.height; ++y)
            std::memcpy(screen + (b.top + y) * SCREENPITCH + b.left,
                        &b.pixels[static_cast<std::size_t>(y * b.width)],
                        static_cast<std::size_t>(b.width));
    // Dimmed evenly, so the text reads over it (colour map rows: 0 full
    // brightness, 31 darkest).
    const std::uint8_t* dim = &look.colormap[25 * 256];
    for (int i = 0; i < SCREENPITCH * SCREENHEIGHT; ++i)
        screen[i] = dim[screen[i]];
    // The frame: a band at the top and the bottom, lines on the picture's
    // edges (render/v_tabs).
    if (look.playpal.size() >= 768)
        V_DrawFrameBands(look.playpal.data());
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
