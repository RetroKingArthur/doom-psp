// SPDX-License-Identifier: GPL-2.0-or-later
#include "sys/i_busy.h"

#include "core/doomdef.h"
#include "core/m_argv.h"
#include "core/z_zone.h"
#include "platform/Platform.h"
#include "render/r_hw.h"
#include "render/v_video.h"
#include "sys/i_video.h"
#include "wad/w_wad.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

namespace engine {

namespace {

constexpr std::uint64_t kShowAfterUs = 333000; // a quick load shows nothing
constexpr std::uint64_t kTurnEveryUs = 66000;
constexpr int kSpokes = 12;
constexpr int kRing = 12;                // the ring's radius, in pixels
constexpr int kShade = 30;               // the darkened round it reaches this far
constexpr const char* kText = "LOADING"; // under the wheel
constexpr int kTextGap = 8;              // between the ring and the text

int g_depth = 0;              // Begin/End pairs open
std::uint64_t g_since = 0;    // when the work began
std::uint64_t g_drawnAt = 0;  // the wheel last drawn (0: not yet)
int g_turn = 0;               // its leading spoke
std::vector<byte> g_under;    // the frame it is drawn over, as it was
std::vector<byte> g_backdrop; // the same, darkened round the wheel
byte g_fire[kSpokes] = {};    // the spokes: the leader's white-hot, the trail to dark red
byte g_glow = 0;              // round the leader
byte g_black = 0;             // for the hardware view's see-through colour
std::vector<byte> g_shades;   // the colour map's rows 0-22 (empty: none)
std::vector<byte> g_palette;  // I_BusyPalette's (no game loaded)

std::uint64_t now()
{
    return platform::system().microseconds();
}

// The palette's colour nearest to r, g, b.
byte nearest(const byte* playpal, int r, int g, int b)
{
    int best = 0, bestDist = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = playpal[i * 3] - r, dg = playpal[i * 3 + 1] - g, db = playpal[i * 3 + 2] - b;
        const int dist = dr * dr + dg * dg + db * db;
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return static_cast<byte>(best);
}

int centreX()
{
    return SCREENWIDTH / 2;
}

int centreY()
{
    return SCREENHEIGHT / 2;
}

// The wheel's colours, as the work begins: the spokes in fire's colours from
// the game's palette (none loaded: I_BusyPalette's), and the colour map's
// rows that darken round it. Taken here, never as it is drawn: a tick may
// come in the middle of a read (FileSystem::setReadWait), where reading
// the WAD again or taking zone memory is not safe.
void takeColours()
{
    const byte* playpal =
        W_CheckNumForName("PLAYPAL") >= 0 ? W_CacheLumpNameAs<byte>("PLAYPAL", PU_CACHE) : nullptr;
    if (!playpal && !g_palette.empty())
        playpal = g_palette.data();
    g_shades.clear();
    if (W_CheckNumForName("COLORMAP") >= 0) {
        const byte* colormap = W_CacheLumpNameAs<byte>("COLORMAP", PU_CACHE);
        g_shades.assign(colormap, colormap + 23 * 256);
    }
    g_black = playpal ? nearest(playpal, 0, 0, 0) : 0;
    // Fire's colours: white-hot, yellow, orange, red, dark red.
    struct Rgb
    {
        int r, g, b;
    };
    static constexpr Rgb kStops[] = {{255, 255, 210}, {255, 220, 90}, {244, 150, 24},
                                     {210, 72, 8},    {150, 24, 4},   {80, 8, 0}};
    for (int i = 0; i < kSpokes; ++i) {
        const double at = static_cast<double>(i) / (kSpokes - 1) * (std::size(kStops) - 1);
        const auto k = std::min(static_cast<std::size_t>(at), std::size(kStops) - 2);
        const double f = at - static_cast<double>(k);
        const Rgb& a = kStops[k];
        const Rgb& b = kStops[k + 1];
        g_fire[i] = playpal ? nearest(playpal, static_cast<int>(a.r + (b.r - a.r) * f),
                                      static_cast<int>(a.g + (b.g - a.g) * f),
                                      static_cast<int>(a.b + (b.b - a.b) * f))
                            : static_cast<byte>(176 + i);
    }
    g_glow = playpal ? nearest(playpal, 200, 64, 8) : g_fire[3];
}

// The frame under the wheel, kept the first time it is drawn: the last one
// shown. A level drawn by the hardware leaves the see-through colour where
// its 3D view was (no scene comes now): black there. The backdrop: the same,
// darkened round the wheel by the game's own colour map (as Doom darkens
// what is far), most at its middle, less and less to its edge, so it blends
// into the picture.
void keepFrame()
{
    const std::size_t size = static_cast<std::size_t>(SCREENWIDTH) * SCREENHEIGHT;
    g_under.assign(screens[0], screens[0] + size);
    if (R_HwShouldRender()) {
        const byte key = static_cast<byte>(R_HwKey());
        for (byte& pixel : g_under)
            if (pixel == key)
                pixel = g_black;
    }
    g_backdrop = g_under;
    if (!g_shades.empty()) {
        const int cx = centreX(), cy = centreY();
        for (int y = cy - kShade; y <= cy + kShade; ++y)
            for (int x = cx - kShade; x <= cx + kShade; ++x) {
                if (x < 0 || x >= SCREENWIDTH || y < 0 || y >= SCREENHEIGHT)
                    continue;
                const double d =
                    std::sqrt(static_cast<double>((x - cx) * (x - cx) + (y - cy) * (y - cy)));
                if (d >= kShade)
                    continue;
                // Colour map rows: 0 full light, 31 darkest; 22 at the middle.
                const double fall = 1.0 - d / kShade;
                const int row = static_cast<int>(std::lround(22.0 * fall * fall * (3 - 2 * fall)));
                byte& pixel = g_backdrop[static_cast<std::size_t>(y) * SCREENWIDTH + x];
                pixel = g_shades[static_cast<std::size_t>(row) * 256 + pixel];
            }
    }
}

// The text's letters: 5 x 7 pixels.
struct Glyph
{
    char c;
    const char* rows[7];
};
constexpr Glyph kFont[] = {
    {'A', {".XXX.", "X...X", "X...X", "XXXXX", "X...X", "X...X", "X...X"}},
    {'D', {"XXXX.", "X...X", "X...X", "X...X", "X...X", "X...X", "XXXX."}},
    {'G', {".XXX.", "X...X", "X....", "X.XXX", "X...X", "X...X", ".XXXX"}},
    {'I', {".XXX.", "..X..", "..X..", "..X..", "..X..", "..X..", ".XXX."}},
    {'L', {"X....", "X....", "X....", "X....", "X....", "X....", "XXXXX"}},
    {'N', {"X...X", "X...X", "XX..X", "X.X.X", "X..XX", "X...X", "X...X"}},
    {'O', {".XXX.", "X...X", "X...X", "X...X", "X...X", "X...X", ".XXX."}},
};

void plot(int x, int y, byte colour)
{
    if (x >= 0 && x < SCREENWIDTH && y >= 0 && y < SCREENHEIGHT)
        screens[0][y * SCREENWIDTH + x] = colour;
}

// The text's pixels, one colour, from (x, y).
void letters(const char* text, int x, int y, byte colour)
{
    for (; *text; ++text, x += 6)
        for (const Glyph& g : kFont)
            if (g.c == *text)
                for (int row = 0; row < 7; ++row)
                    for (int col = 0; col < 5; ++col)
                        if (g.rows[row][col] == 'X')
                            plot(x + col, y + row, colour);
}

// The text under the wheel, its middle at x: outlined in black, a shadow,
// then fire's yellow.
void drawText(int x, int y)
{
    const int width = static_cast<int>(std::strlen(kText)) * 6 - 1;
    x -= width / 2;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            letters(kText, x + dx, y + dy, g_black);
    letters(kText, x + 2, y + 2, g_black);
    letters(kText, x, y, g_fire[1]);
}

// A round spot of that radius (in pixels).
void disc(int cx, int cy, int radius, byte colour)
{
    for (int y = cy - radius; y <= cy + radius; ++y)
        for (int x = cx - radius; x <= cx + radius; ++x)
            if (x >= 0 && x < SCREENWIDTH && y >= 0 && y < SCREENHEIGHT &&
                (x - cx) * (x - cx) + (y - cy) * (y - cy) <= radius * radius + radius)
                screens[0][y * SCREENWIDTH + x] = colour;
}

void drawWheel()
{
    std::memcpy(screens[0], g_backdrop.data(), g_backdrop.size());
    const int cx = centreX(), cy = centreY();
    // The trail first, the leader last (over it), glowing.
    for (int behind = kSpokes - 1; behind >= 0; --behind) {
        const int i = (g_turn - behind + kSpokes) % kSpokes;
        const double angle = 6.283185307179586 * i / kSpokes - 1.5707963267948966;
        const int x = cx + static_cast<int>(std::lround(std::cos(angle) * kRing));
        const int y = cy + static_cast<int>(std::lround(std::sin(angle) * kRing));
        if (behind == 0)
            disc(x, y, 3, g_glow);
        disc(x, y, behind < 4 ? 2 : 1, g_fire[behind]);
    }
    drawText(cx, cy + kRing + kTextGap);
    platform::video().present(screens[0]);
    // -busyshot N: the emulator's display captured at the wheel's Nth frame
    // (a screenshot of it, for tests).
    static int frames = 0;
    if (const int shot = M_ParmInt("-busyshot", 0); shot > 0 && ++frames == shot)
        platform::video().captureDisplay();
}

} // namespace

void I_BusyBegin(bool atOnce)
{
    if (g_depth++ > 0)
        return;
    g_since = atOnce ? now() - kShowAfterUs : now();
    g_drawnAt = 0;
    g_turn = 0;
    takeColours();
}

void I_BusyPalette(const std::uint8_t* rgb)
{
    g_palette.assign(rgb, rgb + 256 * 3);
}

void I_BusyTick()
{
    if (g_depth == 0)
        return;
    const std::uint64_t t = now();
    if (t - g_since < kShowAfterUs || (g_drawnAt != 0 && t - g_drawnAt < kTurnEveryUs))
        return;
    // (Nothing shown yet, as before the first frame with -iwad: no frame
    // to turn over, nor colours to turn in.)
    if (!I_GraphicsUp())
        return;
    if (g_drawnAt == 0)
        keepFrame();
    g_drawnAt = t;
    g_turn = (g_turn + 1) % kSpokes;
    drawWheel();
}

void I_BusyEnd()
{
    if (g_depth == 0)
        return;
    --g_depth;
    if (g_depth > 0)
        return;
    // The frame as it was (the game draws its next one over it).
    if (g_drawnAt != 0)
        std::memcpy(screens[0], g_under.data(), g_under.size());
    g_drawnAt = 0;
}

} // namespace engine
