// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/r_distance.h"

#include "core/per_game.h"
#include "game/m_settings.h"
#include "platform/Platform.h"
#include "render/r_renderer.h"

#include <algorithm>
#include <cstdint>

namespace engine {

namespace {

// GRAPHICS: DRAW DISTANCE's, in map units (FULL: all the way).
constexpr int kDrawDistances[] = {0, 2048, 1536, 1024};

// DRAW DISTANCE AUTO: the distance now (0: all of it), the frame rate seen
// (smoothed), when the last frame started.
float g_autoDistance = 0;
float g_autoFps = 0;
std::uint64_t g_autoLast = 0;
// Where AUTO starts drawing nearer, and past which it draws all again.
constexpr float kAutoTop = 4096.0f;

// This frame's distance (0: all of it). AUTO: nearer each frame while the
// frame rate is below AUTO BELOW's, down to AUTO DOWN TO's: by 1.5% just
// under it, up to a sixth of the way a frame far under it (9 fps against
// 25: MEDIUM within half a second, where 3% a frame took three); back
// out once it is a fifth above (between the two it stays: no swinging),
// and all of it again past kAutoTop. A frame over a quarter of a second
// (a pause, a level loading) says nothing about the frame rate.
float distanceNow()
{
    const Settings& set = M_Settings();
    const int mode = std::clamp(set.video_draw_distance, 0, 4);
    if (mode < 4) {
        g_autoDistance = 0;
        g_autoFps = 0;
        g_autoLast = 0;
        return static_cast<float>(kDrawDistances[mode]);
    }
    const std::uint64_t now = platform::system().microseconds();
    const std::uint64_t took = now - g_autoLast;
    // (Asked twice in a frame, the hardware's view and the software's under
    // a wipe: the frame's distance again, not a frame of a few ms.)
    if (g_autoLast != 0 && took < 4000)
        return g_autoDistance;
    const bool first = g_autoLast == 0;
    g_autoLast = now;
    if (first || took == 0 || took > 250000)
        return g_autoDistance;
    const float fps = 1e6f / static_cast<float>(took);
    g_autoFps = g_autoFps == 0 ? fps : g_autoFps * 0.9f + fps * 0.1f;
    const auto target = static_cast<float>(std::clamp(set.video_auto_fps, 15, 30));
    const auto nearest = static_cast<float>(kDrawDistances[std::clamp(set.video_auto_limit, 1, 3)]);
    if (g_autoFps < target) {
        const float under = std::min(1.0f, (target - g_autoFps) / target);
        const float step = std::min(0.17f, 0.015f + 0.25f * under);
        g_autoDistance =
            g_autoDistance == 0 ? kAutoTop : std::max(nearest, g_autoDistance * (1.0f - step));
    } else if (g_autoDistance != 0 && g_autoFps > target * 1.2f) {
        g_autoDistance *= 1.02f;
        if (g_autoDistance >= kAutoTop)
            g_autoDistance = 0;
    }
    return g_autoDistance;
}

} // namespace

PER_GAME(g_autoDistance, g_autoFps, g_autoLast);

float R_FrameDrawDistance()
{
    return distanceNow();
}

bool R_DrawDistanceWorks()
{
    switch (R_ViewDrawer()) {
    case ViewDrawer::Hardware:
        return platform::renderer3d()->fogsByDistance();
    case ViewDrawer::Software:
    case ViewDrawer::SoftwareForMemory:
        return true;
    }
    return false;
}

} // namespace engine
