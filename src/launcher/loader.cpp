// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/loader.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "platform/Platform.h"
#include "render/v_video.h"
#include "sys/i_busy.h"
#include "sys/i_system.h"
#include "sys/i_video.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <iterator>

namespace engine::launcher {

namespace {

// The palette until a game's: black, then fire's colours (dark red through
// orange to white), the wheel's and its text's.
void firePalette(byte* palette)
{
    struct Rgb
    {
        int r, g, b;
    };
    static constexpr Rgb kStops[] = {{0, 0, 0},       {48, 8, 4},     {120, 16, 4},
                                     {200, 48, 8},    {232, 112, 16}, {248, 184, 56},
                                     {255, 240, 168}, {255, 255, 255}};
    constexpr int kCount = 48;
    constexpr auto kLast = static_cast<float>(std::size(kStops) - 1);
    for (int i = 0; i < kCount; ++i) {
        const float at = static_cast<float>(i) / (kCount - 1) * kLast;
        const auto k = std::min(static_cast<std::size_t>(at), std::size(kStops) - 2);
        const float f = at - static_cast<float>(k);
        const Rgb& a = kStops[k];
        const Rgb& b = kStops[k + 1];
        palette[i * 3] = static_cast<byte>(static_cast<float>(a.r) + (b.r - a.r) * f);
        palette[i * 3 + 1] = static_cast<byte>(static_cast<float>(a.g) + (b.g - a.g) * f);
        palette[i * 3 + 2] = static_cast<byte>(static_cast<float>(a.b) + (b.b - a.b) * f);
    }
}

} // namespace

Loader& L_Loader()
{
    static Loader loader;
    PER_GAME(loader);
    return loader;
}

void Loader::begin()
{
    if (begun_)
        return;
    begun_ = true;
    I_InitGraphics();
    byte palette[256 * 3] = {};
    firePalette(palette);
    I_SetPalette(palette);
    std::memset(screens[0], 0, static_cast<std::size_t>(SCREENWIDTH) * SCREENHEIGHT);
    platform::video().present(screens[0]);
    I_BusyBegin(BusyLook::AtOnce);
    I_BusyTick();
    I_Printf("loader: the wheel on the screen at %llu ms\n",
             static_cast<unsigned long long>(platform::system().microseconds() / 1000));
}

void Loader::tick()
{
    if (begun_ && !finished_)
        I_BusyTick();
}

void Loader::finish()
{
    if (!begun_ || finished_)
        return;
    finished_ = true;
    I_BusyEnd();
}

} // namespace engine::launcher
