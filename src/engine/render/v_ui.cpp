// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_ui.h"

#include "core/doomdef.h"
#include "render/r_defs.h"
#include "render/v_video.h"

#include <algorithm>
#include <cstring>

namespace engine {

namespace {

int g_uiOn = 0; // V_UiOns living
// The rooms on the frame of g_uiFrameWidth x g_uiFrameHeight: the UI's, and
// the frame's own pixels (made again only when the frame's size changes:
// they are asked a pixel at a time).
V_UiRoom g_uiRoom, g_uiFrameRoom;
int g_uiFrameWidth = -1, g_uiFrameHeight = -1;

// The room now: the UI's on the frame (V_UiOn), else the frame's pixels.
const V_UiRoom& room()
{
    if (g_uiFrameWidth != SCREENWIDTH || g_uiFrameHeight != SCREENHEIGHT) {
        g_uiFrameWidth = SCREENWIDTH;
        g_uiFrameHeight = SCREENHEIGHT;
        g_uiRoom = V_UiFor(SCREENWIDTH, SCREENHEIGHT);
        g_uiFrameRoom = V_UiRoom{1, SCREENWIDTH, SCREENHEIGHT, 0, 0};
    }
    return g_uiOn ? g_uiRoom : g_uiFrameRoom;
}

} // namespace

V_UiRoom V_UiFor(int frameWidth, int frameHeight)
{
    V_UiRoom r;
    r.scale = std::max(1, std::min(frameWidth / kUiRoomWidth, frameHeight / kUiRoomHeight));
    r.width = frameWidth / r.scale;
    r.height = frameHeight / r.scale;
    r.left = (frameWidth - r.width * r.scale) / 2;
    r.top = (frameHeight - r.height * r.scale) / 2;
    return r;
}

V_UiOn::V_UiOn()
{
    ++g_uiOn;
}

V_UiOn::~V_UiOn()
{
    --g_uiOn;
}

const V_UiRoom& V_UiNow()
{
    return room();
}

bool V_UiActive()
{
    return g_uiOn > 0;
}

int V_UiScale()
{
    return room().scale;
}

int V_UiWidth()
{
    return room().width;
}

int V_UiHeight()
{
    return room().height;
}

void V_UiFill(int x, int y, int width, int height, byte colour)
{
    const V_UiRoom& r = room();
    const int x0 = std::max(x, 0), x1 = std::min(x + width, r.width);
    const int y0 = std::max(y, 0), y1 = std::min(y + height, r.height);
    if (x0 >= x1 || y0 >= y1)
        return;
    const int s = r.scale;
    const std::size_t count = static_cast<std::size_t>(x1 - x0) * s;
    for (int row = y0 * s; row < y1 * s; ++row)
        std::memset(screens[0] + (r.top + row) * SCREENPITCH + r.left + x0 * s, colour, count);
}

void V_UiPut(int x, int y, byte colour)
{
    const V_UiRoom& r = room();
    if (x < 0 || y < 0 || x >= r.width || y >= r.height)
        return;
    const int s = r.scale;
    byte* at = screens[0] + (r.top + y * s) * SCREENPITCH + r.left + x * s;
    if (s == 1) {
        *at = colour;
        return;
    }
    for (int i = 0; i < s; ++i, at += SCREENPITCH)
        std::memset(at, colour, static_cast<std::size_t>(s));
}

void V_UiRemap(int x, int y, int width, int height, const byte* map)
{
    const V_UiRoom& r = room();
    const int x0 = std::max(x, 0), x1 = std::min(x + width, r.width);
    const int y0 = std::max(y, 0), y1 = std::min(y + height, r.height);
    if (x0 >= x1 || y0 >= y1)
        return;
    const int s = r.scale;
    for (int row = y0 * s; row < y1 * s; ++row) {
        byte* const line = screens[0] + (r.top + row) * SCREENPITCH + r.left;
        for (int px = x0 * s; px < x1 * s; ++px)
            line[px] = map[line[px]];
    }
}

void V_UiPatch(int x, int y, const patch_t* patch, const byte* remap)
{
    if (!patch)
        return;
    x -= SHORT(patch->leftoffset);
    y -= SHORT(patch->topoffset);
    const int width = SHORT(patch->width);
    for (int col = 0; col < width; ++col)
        for (const post_t* post = patch->column(col); !post->isEnd(); post = post->next()) {
            const byte* pixel = post->pixels();
            for (int i = 0; i < post->length; ++i, ++pixel)
                V_UiPut(x + col, y + post->topdelta + i, remap ? remap[*pixel] : *pixel);
        }
}

byte V_UiAt(int x, int y)
{
    const V_UiRoom& r = room();
    if (x < 0 || y < 0 || x >= r.width || y >= r.height)
        return 0;
    return screens[0][(r.top + y * r.scale) * SCREENPITCH + r.left + x * r.scale];
}

} // namespace engine
