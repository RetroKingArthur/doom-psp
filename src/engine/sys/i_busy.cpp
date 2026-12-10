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
#include <vector>

namespace engine {

namespace {

constexpr std::uint64_t kShowAfterUs = 333000; // a quick load shows nothing
constexpr std::uint64_t kTurnEveryUs = 66000;
constexpr int kSpokes = 8;

int g_depth = 0;              // Begin/End pairs open
std::uint64_t g_since = 0;    // when the work began
std::uint64_t g_drawnAt = 0;  // the wheel last drawn (0: not yet)
int g_turn = 0;               // its brightest spoke
std::vector<byte> g_under;    // the frame it is drawn over
byte g_shades[kSpokes] = {};  // bright to dark, in the palette shown
byte g_black = 0;

std::uint64_t now()
{
    return platform::system().microseconds();
}

// The palette's colour nearest to a grey of that brightness.
byte nearestGrey(const byte* playpal, int level)
{
    int best = 0, bestDist = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = playpal[i * 3] - level, dg = playpal[i * 3 + 1] - level,
                  db = playpal[i * 3 + 2] - level;
        const int dist = dr * dr + dg * dg + db * db;
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return static_cast<byte>(best);
}

// The frame under the wheel, kept the first time it is drawn: the last one
// shown. A level drawn by the hardware leaves the see-through colour where
// its 3D view was (no scene comes now): black there.
void keepFrame()
{
    const std::size_t size = static_cast<std::size_t>(SCREENWIDTH) * SCREENHEIGHT;
    g_under.assign(screens[0], screens[0] + size);
    const byte* playpal = nullptr;
    if (W_CheckNumForName("PLAYPAL") >= 0)
        playpal = W_CacheLumpNameAs<byte>("PLAYPAL", PU_CACHE);
    const byte black = playpal ? nearestGrey(playpal, 0) : 0;
    g_black = black;
    if (R_HwShouldRender()) {
        const byte key = static_cast<byte>(R_HwKey());
        for (byte& pixel : g_under)
            if (pixel == key)
                pixel = black;
    }
    for (int i = 0; i < kSpokes; ++i)
        g_shades[i] = playpal ? nearestGrey(playpal, 240 - i * 24) : static_cast<byte>(4 + i);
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
    std::memcpy(screens[0], g_under.data(), g_under.size());
    // A dark disc behind, so it reads over any picture; the spokes round it.
    const int cx = SCREENWIDTH - 22, cy = SCREENHEIGHT - 22;
    disc(cx, cy, 16, g_black);
    constexpr double kRadius = 10.0;
    for (int i = 0; i < kSpokes; ++i) {
        const double angle = 6.283185307179586 * i / kSpokes;
        const int x = cx + static_cast<int>(std::lround(std::cos(angle) * kRadius));
        const int y = cy + static_cast<int>(std::lround(std::sin(angle) * kRadius));
        // The brightest spoke leads, the others trail it, darker.
        const int behind = (g_turn - i + kSpokes) % kSpokes;
        disc(x, y, 2, g_shades[behind]);
    }
    platform::video().present(screens[0]);
    // -busyshot N: the emulator's display captured at the wheel's Nth frame
    // (a screenshot of it, for tests).
    static int frames = 0;
    if (const int shot = M_ParmInt("-busyshot", 0); shot > 0 && ++frames == shot)
        platform::video().captureDisplay();
}

} // namespace

void I_BusyBegin()
{
    if (g_depth++ > 0)
        return;
    g_since = now();
    g_drawnAt = 0;
    g_turn = 0;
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
