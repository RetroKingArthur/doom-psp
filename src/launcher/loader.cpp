// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/loader.h"

#include "core/doomdef.h"
#include "core/m_argv.h"
#include "platform/Platform.h"
#include "render/v_video.h"
#include "sys/i_busy.h"
#include "sys/i_system.h"
#include "sys/i_video.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace engine::launcher {

namespace {

// --- Its colours: ramps in one palette ---------------------------------------------

constexpr int kFire = 0; // 0..47: black, through reds and oranges, to white
constexpr int kFireCount = 48;
constexpr int kGrey = 64;  // 64..95: dark to light (stone, metal)
constexpr int kRed = 96;   // 96..127: dark to bright (the title)
constexpr int kGold = 128; // 128..159: dark to light (the words)
constexpr int kRampCount = 32;
constexpr std::uint8_t kBlack = kFire;

struct Rgb
{
    int r, g, b;
};

// The colour at t (0..1) along stops spaced evenly.
Rgb along(const std::vector<Rgb>& stops, float t)
{
    const float at = std::clamp(t, 0.0f, 1.0f) * static_cast<float>(stops.size() - 1);
    const auto i = std::min(static_cast<std::size_t>(at), stops.size() - 2);
    const float f = at - static_cast<float>(i);
    const Rgb& a = stops[i];
    const Rgb& b = stops[i + 1];
    return {static_cast<int>(a.r + (b.r - a.r) * f), static_cast<int>(a.g + (b.g - a.g) * f),
            static_cast<int>(a.b + (b.b - a.b) * f)};
}

void ramp(byte* palette, int first, int count, const std::vector<Rgb>& stops)
{
    for (int i = 0; i < count; ++i) {
        const Rgb c = along(stops, static_cast<float>(i) / static_cast<float>(count - 1));
        palette[(first + i) * 3] = static_cast<byte>(c.r);
        palette[(first + i) * 3 + 1] = static_cast<byte>(c.g);
        palette[(first + i) * 3 + 2] = static_cast<byte>(c.b);
    }
}

// --- Its letters: 5x7, drawn large, shaded as metal ---------------------------------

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
    {':', {".....", "..X..", "..X..", ".....", "..X..", "..X..", "....."}},
    {'-', {".....", ".....", ".....", ".XXX.", ".....", ".....", "....."}},
    {'/', {"....X", "....X", "...X.", "..X..", ".X...", "X....", "X...."}},
    {'!', {"..X..", "..X..", "..X..", "..X..", "..X..", ".....", "..X.."}},
    {'\'', {"..X..", "..X..", ".....", ".....", ".....", ".....", "....."}},
    {'%', {"XX...", "XX..X", "...X.", "..X..", ".X...", "X..XX", "...XX"}},
};

const Glyph* glyphOf(char c)
{
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const Glyph& g : kFont)
        if (g.c == c)
            return &g;
    return nullptr;
}

void plot(int x, int y, std::uint8_t colour)
{
    if (x >= 0 && x < SCREENWIDTH && y >= 0 && y < SCREENHEIGHT)
        screens[0][y * SCREENWIDTH + x] = colour;
}

void fill(int x, int y, int w, int h, std::uint8_t colour)
{
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx)
            plot(xx, yy, colour);
}

int textWidth(const std::string& text, int scale)
{
    return text.empty() ? 0 : static_cast<int>(text.size()) * 6 * scale - scale;
}

// One pass of the text's pixels: each a scale x scale block, coloured by
// its height in the letter (a ramp: light at the top, dark below, a
// highlight along each block's top edge), or one colour (ramp < 0).
void pass(const std::string& text, int x, int y, int scale, int ramp, std::uint8_t colour)
{
    const int height = 7 * scale;
    for (char c : text) {
        if (const Glyph* g = glyphOf(c))
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col) {
                    if (g->rows[row][col] != 'X')
                        continue;
                    for (int dy = 0; dy < scale; ++dy) {
                        const int py = row * scale + dy;
                        std::uint8_t shade = colour;
                        if (ramp >= 0) {
                            int level = kRampCount - 1 - py * (kRampCount - 8) / height;
                            if (dy == 0 && scale > 2)
                                level = kRampCount - 1;
                            shade = static_cast<std::uint8_t>(ramp +
                                                              std::clamp(level, 0, kRampCount - 1));
                        }
                        for (int dx = 0; dx < scale; ++dx)
                            plot(x + col * scale + dx, y + py, shade);
                    }
                }
        x += 6 * scale;
    }
}

// The text, its middle at x: outlined in black, a shadow, then shaded.
void drawTitle(const std::string& text, int x, int y, int scale, int ramp)
{
    x -= textWidth(text, scale) / 2;
    const int edge = std::max(1, scale / 3);
    for (int dy = -edge; dy <= edge; ++dy)
        for (int dx = -edge; dx <= edge; ++dx)
            pass(text, x + dx, y + dy, scale, -1, kBlack);
    pass(text, x + edge + 1, y + edge + 1, scale, -1, kBlack);
    pass(text, x, y, scale, ramp, 0);
}

// --- The background: dark stone, lighter lower down ---------------------------------

std::uint32_t hash(int x, int y)
{
    std::uint32_t h =
        static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

void drawStone()
{
    for (int y = 0; y < SCREENHEIGHT; ++y)
        for (int x = 0; x < SCREENWIDTH; ++x) {
            // Blocks of stone (16 x 12, every other row shifted), their
            // seams dark, a grain in each.
            const int bx = (x + (y / 12 % 2) * 8) % 16, by = y % 12;
            const bool seam = bx == 0 || by == 0;
            const int grain = static_cast<int>(hash(x / 2, y / 2) % 4);
            const int depth = y * 6 / SCREENHEIGHT;
            const int level = seam ? 0 : std::clamp(2 + depth + grain, 0, 10);
            screens[0][y * SCREENWIDTH + x] = static_cast<std::uint8_t>(kGrey + level);
        }
}

// --- The fire, along the bottom -----------------------------------------------------

constexpr int kFireWidth = 108; // cells: 4 pixels across (432)
constexpr int kFireHeight = 36; // and 2 down (72)
constexpr int kFireTop = SCREENHEIGHT - kFireHeight * 2;

} // namespace

Loader& L_Loader()
{
    static Loader loader;
    return loader;
}

void Loader::burn()
{
    if (fire_.empty()) {
        fire_.assign(kFireWidth * kFireHeight, 0);
        // The bottom row: the fire's source, hottest.
        std::fill(fire_.end() - kFireWidth, fire_.end(), static_cast<std::uint8_t>(kFireCount - 1));
        // Already burning when first shown.
        for (int i = 0; i < kFireHeight * 2; ++i)
            burn();
    }
    // Each cell takes the heat of the one below it, cooler by 0 to 3 and
    // carried a little sideways (the wind), at random: flames, ragged at
    // their tips.
    for (int x = 0; x < kFireWidth; ++x)
        for (int y = 1; y < kFireHeight; ++y) {
            seed_ ^= seed_ << 13;
            seed_ ^= seed_ >> 17;
            seed_ ^= seed_ << 5;
            const int r = static_cast<int>(seed_ & 3);
            const int from = y * kFireWidth + x;
            const int to = std::clamp(from - kFireWidth - r + 1, 0, kFireWidth * kFireHeight - 1);
            const int heat = fire_[static_cast<std::size_t>(from)];
            fire_[static_cast<std::size_t>(to)] = static_cast<std::uint8_t>(std::max(0, heat - r));
        }
}

void Loader::start()
{
    if (started_)
        return;
    started_ = true;
    I_InitGraphics();
    byte palette[256 * 3] = {};
    ramp(palette, kFire, kFireCount,
         {{0, 0, 0},
          {48, 8, 4},
          {120, 16, 4},
          {200, 48, 8},
          {232, 112, 16},
          {248, 184, 56},
          {255, 240, 168},
          {255, 255, 255}});
    ramp(palette, kGrey, kRampCount, {{8, 8, 8}, {48, 44, 40}, {120, 112, 104}, {216, 208, 200}});
    ramp(palette, kRed, kRampCount,
         {{40, 0, 0}, {112, 8, 0}, {188, 24, 8}, {236, 72, 24}, {255, 168, 96}});
    ramp(palette, kGold, kRampCount, {{64, 32, 0}, {160, 96, 8}, {232, 176, 48}, {255, 240, 160}});
    I_SetPalette(palette);
    // (No game loaded yet: the wheel takes its colours from these.)
    I_BusyPalette(palette);
    if (wheelOnly_) {
        std::memset(screens[0], kBlack, static_cast<std::size_t>(SCREENWIDTH) * SCREENHEIGHT);
        platform::video().present(screens[0]);
        I_BusyBegin();
        wheelTurning_ = true;
    }
}

void Loader::finish()
{
    if (!started_ || finished_)
        return;
    finished_ = true;
    if (wheelTurning_) {
        I_BusyEnd();
        wheelTurning_ = false;
    } else {
        I_Printf("loader: %d frames drawn in %d ms\n", frames_,
                 static_cast<int>(drawingUs_ / 1000));
    }
}

void Loader::show(Stage stage, int done, int total)
{
    struct Step
    {
        const char* words;
        int from, to; // its stretch, in percent
    };
    static constexpr Step kSteps[] = {
        {"FINDING YOUR GAMES", 0, 45}, {"PREPARING THE LAUNCHER", 45, 55},
        {"STARTING SOUND", 55, 60},    {"READING SONGS AND FONTS", 60, 100},
        {"READY", 100, 100},
    };
    const Step& step = kSteps[static_cast<int>(stage)];
    const int percent =
        step.from + (total > 0 ? (step.to - step.from) * std::clamp(done, 0, total) / total : 0);
    if (finished_)
        return;
    const std::uint64_t now = platform::system().microseconds() / 1000;
    const bool ready = stage == Stage::Ready;
    start();
    percent_ = std::max(percent, percent_); // (never back)
    words_ = step.words;
    if (wheelOnly_) {
        I_BusyTick();
    } else if (frames_ == 0 || ready || now - drawnAt_ >= 33) {
        // (Each frame waits for the screen: drawn as the percentage moved,
        // 85 of them took a second and more.)
        drawnAt_ = now;
        draw(step.words, percent_);
    }
    if (ready)
        finish();
}

void Loader::keepMoving()
{
    if (!started_ || finished_ || wheelOnly_)
        return;
    const std::uint64_t now = platform::system().microseconds() / 1000;
    if (now - drawnAt_ < 33)
        return;
    drawnAt_ = now;
    draw(words_, percent_);
}

void Loader::draw(const char* what, int percent)
{
    const std::uint64_t began = platform::system().microseconds();
    drawStone();

    // The fire, below everything: each cell 4 x 2 pixels, centred.
    burn();
    const int fireLeft = (SCREENWIDTH - kFireWidth * 4) / 2;
    for (int y = 0; y < kFireHeight; ++y)
        for (int x = 0; x < kFireWidth; ++x) {
            const std::uint8_t heat = fire_[static_cast<std::size_t>(y * kFireWidth + x)];
            if (heat > 2)
                fill(fireLeft + x * 4, kFireTop + y * 2, 4, 2,
                     static_cast<std::uint8_t>(kFire + heat));
        }

    const int middle = SCREENWIDTH / 2;
    drawTitle("DOOM", middle, 22, 7, kRed);
    drawTitle("PSP EDITION", middle, 80, 2, kGrey);
    drawTitle(what, middle, 112, 2, kGold);

    // The bar, 0 to 100: a bevelled frame, filled with the fire's colours
    // (dark red at the left, yellow at the right), its percentage beside.
    constexpr int kBarWidth = 220, kBarHeight = 8;
    const int left = middle - kBarWidth / 2 - 14;
    constexpr int kBarTop = 136;
    fill(left - 3, kBarTop - 3, kBarWidth + 6, kBarHeight + 6, kBlack);
    fill(left - 2, kBarTop - 2, kBarWidth + 4, 1, static_cast<std::uint8_t>(kGrey + 24));
    fill(left - 2, kBarTop - 2, 1, kBarHeight + 4, static_cast<std::uint8_t>(kGrey + 24));
    fill(left - 2, kBarTop + kBarHeight + 1, kBarWidth + 4, 1,
         static_cast<std::uint8_t>(kGrey + 6));
    fill(left + kBarWidth + 1, kBarTop - 2, 1, kBarHeight + 4,
         static_cast<std::uint8_t>(kGrey + 6));
    const int filled = kBarWidth * std::clamp(percent, 0, 100) / 100;
    for (int x = left; x < left + filled; ++x) {
        const int level = 12 + (x - left) * (kFireCount - 16) / kBarWidth;
        for (int y = 0; y < kBarHeight; ++y)
            plot(x, kBarTop + y,
                 static_cast<std::uint8_t>(kFire +
                                           std::clamp(level + (y < 2 ? 4 : 0), 0, kFireCount - 1)));
    }
    const std::string shown = std::to_string(std::clamp(percent, 0, 100)) + "%";
    drawTitle(shown, left + kBarWidth + 8 + textWidth(shown, 2) / 2, kBarTop - 3, 2, kGold);
    platform::video().present(screens[0]);
    drawingUs_ += platform::system().microseconds() - began;

    // -loadershot N: this frame, the emulator's display captured.
    ++frames_;
    if (const int shot = M_ParmInt("-loadershot", 0); shot > 0 && frames_ == shot)
        platform::video().captureDisplay();
}

} // namespace engine::launcher
