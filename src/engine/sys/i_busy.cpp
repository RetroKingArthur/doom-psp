// SPDX-License-Identifier: GPL-2.0-or-later
#include "sys/i_busy.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "core/m_argv.h"
#include "core/z_zone.h"
#include "platform/Platform.h"
#include "render/r_renderer.h"
#include "render/v_video.h"
#include "sys/i_video.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

namespace engine {

namespace {

constexpr std::uint64_t kShowAfterUs = 333000; // a quick load shows nothing
constexpr std::uint64_t kFrameUs = 33000;      // its frames (a thread's), 30 a second
constexpr std::uint64_t kTickFrameUs = 66000;  // drawn by ticks instead: 15
constexpr std::uint64_t kAgainUs = 1000000;    // a load within a second of another: at once
constexpr double kTurnsPerSecond = 1.25;
constexpr int kSpokes = 12;
constexpr int kRing = 12;                // the ring's radius, in pixels
constexpr int kShade = 30;               // the darkened round it reaches this far
constexpr const char* kText = "LOADING"; // under the wheel (or I_BusySetText's)
constexpr int kTextGap = 8;              // between the ring and the text
constexpr int kMeltTicsPerSecond = 35;   // Doom's melt, at its own pace

int g_depth = 0;              // Begin/End pairs open
std::uint64_t g_since = 0;    // when the wheel shows (the work began, or later)
std::uint64_t g_endedAt = 0;  // the last work's end
std::uint64_t g_drawnAt = 0;  // ticks: the wheel last drawn (0: not yet)
bool g_animated = false;      // drawn by a thread of its own (else by ticks)
bool g_kept = false;          // the frame under it kept
std::vector<byte> g_under;    // the frame it is drawn over, as it was
std::vector<byte> g_backdrop; // the same, darkened round the wheel (melting: black)
std::vector<byte> g_frame;    // the frame drawn, shown
byte g_fire[kSpokes] = {};    // the spokes: the leader's white-hot, the trail to dark red
byte g_glow = 0;              // round the leader
byte g_black = 0;             // for the hardware view's see-through colour
std::vector<byte> g_shades;   // the colour map's rows 0-22 (empty: none)

// The melt (Doom's screen wipe): the frame under it running down in columns
// two pixels wide, each its own way behind, the wheel on black behind them.
bool g_melting = false;
bool g_hidden = false;    // shown not at all (-precache)
bool g_wheel = true;      // drawn (MeltAway: not)
bool g_meltShown = false; // the picture on the screen kept (Video::keepShownFrame): melted whole
std::vector<int> g_meltY; // each column's drop (negative: not started)
int g_meltTics = 0;       // steps made
std::uint32_t g_meltSeed = 0x9e3779b9u;
std::atomic<bool> g_meltDone{true};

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
// the palette on the screen (the launcher's, the loader's, the game's), and
// the colour map's rows that darken round it. Taken here, never as it is
// drawn: a tick may come in the middle of a read (FileSystem::setReadWait),
// where reading the WAD again or taking zone memory is not safe.
void takeColours()
{
    const byte* playpal = I_ShownPalette();
    if (!playpal && W_CheckNumForName("PLAYPAL") >= 0)
        playpal = W_CacheLumpNameAs<byte>("PLAYPAL", PU_CACHE);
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

// The frame under the wheel: the last one shown. A level drawn by the
// hardware leaves the see-through colour where its 3D view was (no scene
// comes now): black there. The backdrop: the same, darkened round the
// wheel by the game's own colour map (as Doom darkens what is far), most at
// its middle, less and less to its edge, so it blends into the picture;
// melting, black (the frame runs down off it).
void keepFrame()
{
    const std::size_t size = static_cast<std::size_t>(SCREENWIDTH) * SCREENHEIGHT;
    g_under.assign(screens[0], screens[0] + size);
    if (const int key = R_SeeThroughIndex(); key >= 0) {
        for (byte& pixel : g_under)
            if (pixel == key)
                pixel = g_black;
    }
    g_frame.assign(size, g_black);
    if (g_melting) {
        g_backdrop.assign(size, g_black);
        return;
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
    {'C', {".XXX.", "X...X", "X....", "X....", "X....", "X...X", ".XXX."}},
    {'D', {"XXXX.", "X...X", "X...X", "X...X", "X...X", "X...X", "XXXX."}},
    {'E', {"XXXXX", "X....", "X....", "XXXX.", "X....", "X....", "XXXXX"}},
    {'F', {"XXXXX", "X....", "X....", "XXXX.", "X....", "X....", "X...."}},
    {'G', {".XXX.", "X...X", "X....", "X.XXX", "X...X", "X...X", ".XXXX"}},
    {'H', {"X...X", "X...X", "X...X", "XXXXX", "X...X", "X...X", "X...X"}},
    {'I', {".XXX.", "..X..", "..X..", "..X..", "..X..", "..X..", ".XXX."}},
    {'K', {"X...X", "X..X.", "X.X..", "XX...", "X.X..", "X..X.", "X...X"}},
    {'L', {"X....", "X....", "X....", "X....", "X....", "X....", "XXXXX"}},
    {'M', {"X...X", "XX.XX", "X.X.X", "X.X.X", "X...X", "X...X", "X...X"}},
    {'N', {"X...X", "X...X", "XX..X", "X.X.X", "X..XX", "X...X", "X...X"}},
    {'O', {".XXX.", "X...X", "X...X", "X...X", "X...X", "X...X", ".XXX."}},
    {'P', {"XXXX.", "X...X", "X...X", "XXXX.", "X....", "X....", "X...."}},
    {'R', {"XXXX.", "X...X", "X...X", "XXXX.", "X.X..", "X..X.", "X...X"}},
    {'S', {".XXXX", "X....", "X....", ".XXX.", "....X", "....X", "XXXX."}},
    {'T', {"XXXXX", "..X..", "..X..", "..X..", "..X..", "..X..", "..X.."}},
    {'U', {"X...X", "X...X", "X...X", "X...X", "X...X", "X...X", ".XXX."}},
    {'W', {"X...X", "X...X", "X...X", "X.X.X", "X.X.X", "XX.XX", "X...X"}},
    {'Y', {"X...X", "X...X", ".X.X.", "..X..", "..X..", "..X..", "..X.."}},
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
    {'%', {"XX...", "XX..X", "...X.", "..X..", ".X...", "X..XX", "...XX"}},
};

// I_BusySetText's: two buffers, the one shown changed at once (the wheel's
// thread reads it while the work writes the other); -1: LOADING.
char g_texts[2][41] = {};
std::atomic<int> g_textShown{-1};

const char* textShown(char (&copy)[41])
{
    const int at = g_textShown.load();
    if (at < 0)
        return kText;
    std::memcpy(copy, g_texts[at], sizeof copy);
    copy[40] = '\0';
    return copy;
}

void plot(byte* frame, int x, int y, byte colour)
{
    if (x >= 0 && x < SCREENWIDTH && y >= 0 && y < SCREENHEIGHT)
        frame[y * SCREENWIDTH + x] = colour;
}

// The text's pixels, one colour, from (x, y).
void letters(byte* frame, const char* text, int x, int y, byte colour)
{
    for (; *text; ++text, x += 6)
        for (const Glyph& g : kFont)
            if (g.c == *text)
                for (int row = 0; row < 7; ++row)
                    for (int col = 0; col < 5; ++col)
                        if (g.rows[row][col] == 'X')
                            plot(frame, x + col, y + row, colour);
}

// The text under the wheel, its middle at x: outlined in black, a shadow,
// then fire's yellow.
void drawText(byte* frame, int x, int y)
{
    char copy[41];
    const char* text = textShown(copy);
    const int width = static_cast<int>(std::strlen(text)) * 6 - 1;
    x -= width / 2;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            letters(frame, text, x + dx, y + dy, g_black);
    letters(frame, text, x + 2, y + 2, g_black);
    letters(frame, text, x, y, g_fire[1]);
}

// A round spot of that radius (in pixels).
void disc(byte* frame, int cx, int cy, int radius, byte colour)
{
    for (int y = cy - radius; y <= cy + radius; ++y)
        for (int x = cx - radius; x <= cx + radius; ++x)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= radius * radius + radius)
                plot(frame, x, y, colour);
}

// The wheel at `seconds` into the work: the ring turning smoothly, the
// leader in front, white-hot and glowing, its trail cooling to dark red.
void drawWheel(byte* frame, double seconds)
{
    constexpr double kTau = 6.283185307179586;
    const int cx = centreX(), cy = centreY();
    const double turned = kTau * kTurnsPerSecond * seconds;
    for (int behind = kSpokes - 1; behind >= 0; --behind) {
        const double angle = turned - kTau * behind / kSpokes - kTau / 4;
        const int x = cx + static_cast<int>(std::lround(std::cos(angle) * kRing));
        const int y = cy + static_cast<int>(std::lround(std::sin(angle) * kRing));
        if (behind == 0)
            disc(frame, x, y, 3, g_glow);
        disc(frame, x, y, behind < 4 ? 2 : 1, g_fire[behind]);
    }
    drawText(frame, cx, cy + kRing + kTextGap);
}

std::uint32_t meltRandom()
{
    g_meltSeed ^= g_meltSeed << 13;
    g_meltSeed ^= g_meltSeed >> 17;
    g_meltSeed ^= g_meltSeed << 5;
    return g_meltSeed;
}

// The columns' start, as Doom's wipe_initMelt: each a little behind or
// ahead of the one before. (Its own random numbers: the game's are its
// demos' and the network's.)
void startMelt()
{
    const int columns = SCREENWIDTH / 2;
    g_meltY.assign(static_cast<std::size_t>(columns), 0);
    g_meltY[0] = -static_cast<int>(meltRandom() % 16);
    for (int i = 1; i < columns; ++i) {
        const int r = static_cast<int>(meltRandom() % 3) - 1;
        g_meltY[static_cast<std::size_t>(i)] =
            std::clamp(g_meltY[static_cast<std::size_t>(i) - 1] + r, -15, 0);
    }
    g_meltTics = 0;
    g_meltDone = false;
}

// One step of Doom's wipe_doMelt: a column not started yet starts; one
// started falls faster, then 8 pixels a step. Whether any is still on screen.
bool meltStep()
{
    bool going = false;
    for (int& y : g_meltY) {
        if (y < 0) {
            ++y;
            going = true;
        } else if (y < SCREENHEIGHT) {
            y += std::min(y < 16 ? y + 1 : 8, SCREENHEIGHT - y);
            going = true;
        }
    }
    return going;
}

// The frame at `t`: the backdrop, the wheel, and (melting) what is left of
// the frame that was there, its columns run down over them.
void compose(std::uint64_t t)
{
    std::memcpy(g_frame.data(), g_backdrop.data(), g_frame.size());
    if (g_wheel)
        drawWheel(g_frame.data(), static_cast<double>(t - g_since) / 1e6);
    if (!g_melting || g_meltDone)
        return;
    const auto due = static_cast<int>((t - g_since) * kMeltTicsPerSecond / 1000000);
    bool going = true;
    while (g_meltTics < due && going) {
        going = meltStep();
        ++g_meltTics;
    }
    if (!going) {
        g_meltDone = true;
        return;
    }
    if (g_meltShown)
        return; // (the platform melts the kept picture as it presents)
    for (int column = 0; column < static_cast<int>(g_meltY.size()); ++column) {
        const int drop = std::max(0, g_meltY[static_cast<std::size_t>(column)]);
        for (int y = drop; y < SCREENHEIGHT; ++y)
            for (int x = column * 2; x < column * 2 + 2; ++x)
                g_frame[static_cast<std::size_t>(y) * SCREENWIDTH + x] =
                    g_under[static_cast<std::size_t>(y - drop) * SCREENWIDTH + x];
    }
}

void show()
{
    if (g_melting && g_meltShown && !g_meltDone)
        platform::video().presentMelting(g_frame.data(), g_meltY.data(),
                                         static_cast<int>(g_meltY.size()), SCREENHEIGHT);
    else
        platform::video().present(g_frame.data());
    // -busyshot N: the emulator's display captured at the wheel's Nth frame
    // (a screenshot of it, for tests).
    static int frames = 0;
    PER_GAME(frames);
    if (const int shot = M_ParmInt("-busyshot", 0); shot > 0 && ++frames == shot)
        platform::video().captureDisplay();
}

// A frame of the thread's (every kFrameUs, whatever the game is busy with).
void animate()
{
    const std::uint64_t t = now();
    if (t < g_since)
        return;
    compose(t);
    show();
}

} // namespace

void I_BusyBegin(BusyLook look)
{
    // Loading: no sleep until the player can act again (D_DoomLoop, the
    // launcher's screens).
    platform::system().keepAwake(true);
    if (g_depth++ > 0)
        return;
    // Making a game's cache (-precache): its own progress screen shows what
    // happens; no wheel coming and going over it.
    g_hidden = M_CheckParm("-precache") != 0;
    if (g_hidden)
        return;
    const std::uint64_t t = now();
    // (Right after another load, as a level after the game's start: on at
    // once, the wheel not gone for a third of a second.)
    const bool atOnce = look != BusyLook::Delayed || (g_endedAt != 0 && t - g_endedAt < kAgainUs);
    g_since = atOnce ? t : t + kShowAfterUs;
    g_drawnAt = 0;
    g_kept = false;
    g_animated = false;
    takeColours();
    // (Nothing shown yet, as before the first frame with -iwad: no frame to
    // turn over, nor colours to turn in; ticks draw it once there are.)
    if (!I_GraphicsUp())
        return;
    g_melting = look == BusyLook::Melt || look == BusyLook::MeltAway;
    g_wheel = look != BusyLook::MeltAway;
    // (The picture as it is shown, a 3D view too, where the platform can
    // keep it; else the frame.)
    g_meltShown = g_melting && platform::video().keepShownFrame();
    keepFrame();
    g_kept = true;
    if (g_melting) {
        // (One colour, as the black after the launcher's loading: no melt
        // to see, nor to wait for.)
        g_melting = g_meltShown || std::any_of(g_under.begin(), g_under.end(),
                                               [](byte pixel) { return pixel != g_under.front(); });
        if (g_melting)
            startMelt();
        else
            g_backdrop = g_under;
    }
    g_animated = platform::system().startAnimation(&animate, static_cast<int>(kFrameUs / 1000));
}

void I_BusyWaitMelt()
{
    if (!g_animated || g_hidden)
        return;
    const std::uint64_t until = now() + 2000000;
    while (g_melting && !g_meltDone && now() < until)
        platform::system().sleepMicroseconds(10000);
}

void I_BusyStop()
{
    if (!g_animated)
        return;
    I_BusyWaitMelt();
    platform::system().stopAnimation();
    g_animated = false;
}

void I_BusyTick()
{
    if (g_depth == 0 || g_animated || g_hidden)
        return;
    const std::uint64_t t = now();
    if (t < g_since || (g_drawnAt != 0 && t - g_drawnAt < kTickFrameUs))
        return;
    if (!I_GraphicsUp())
        return;
    if (!g_kept) {
        g_melting = false;
        keepFrame();
        g_kept = true;
    }
    g_drawnAt = t;
    compose(t);
    show();
}

bool I_BusyActive()
{
    return g_depth > 0;
}

void I_BusySetText(const char* text)
{
    if (!text) {
        g_textShown.store(-1);
        return;
    }
    const int next = g_textShown.load() == 0 ? 1 : 0;
    std::strncpy(g_texts[next], text, 40);
    g_texts[next][40] = '\0';
    g_textShown.store(next);
}

void I_BusyEnd()
{
    if (g_depth == 0)
        return;
    --g_depth;
    if (g_depth > 0)
        return;
    if (g_animated) {
        // The melt seen through (as Doom's: the screen is not taken from it
        // halfway), then the thread stopped.
        I_BusyWaitMelt();
        platform::system().stopAnimation();
        g_animated = false;
    }
    // The frame as it was (the game draws its next one over it); melted
    // away: black.
    if (g_kept)
        std::memcpy(screens[0], g_melting ? g_backdrop.data() : g_under.data(), g_under.size());
    g_melting = false;
    g_meltDone = true;
    g_kept = false;
    g_drawnAt = 0;
    g_endedAt = now();
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_animated, g_backdrop, g_meltDone, g_meltSeed, g_meltTics, g_meltShown, g_fire, g_glow,
         g_kept, g_black, g_depth, g_frame, g_meltY, g_since, g_under, g_wheel, g_hidden, g_shades,
         g_drawnAt, g_endedAt, g_melting);

} // namespace engine
