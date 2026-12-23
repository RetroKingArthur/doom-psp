// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/r_quality.h"

#include "core/per_game.h"
#include "game/m_settings.h"
#include "platform/Platform.h"
#include "render/r_main.h"
#include "render/r_renderer.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace engine {

namespace {

// GRAPHICS: DRAW DISTANCE's, in map units (FULL: all the way).
constexpr int kDrawDistances[] = {0, 2048, 1536, 1024};
// Where AUTO starts drawing nearer, and past which it draws all again.
constexpr float kAutoTop = 4096.0f;
// After a step taken or undone (DETAIL, SMALLER), how long AUTO waits: its
// effect seen, the frame rate it gained measured.
constexpr std::uint64_t kSettleUs = 1500000;
// A step's gain while not measured yet (a third more frames: SMALLER's
// pixels, DETAIL's columns).
constexpr float kGuessedGain = 1.3f;

struct AutoState
{
    float fps = 0;              // the frame rate seen, smoothed
    std::uint64_t last = 0;     // when the last frame started
    std::uint64_t settle = 0;   // no step taken or undone before then
    float before = 0;           // the frame rate before the last step
    float* measuring = nullptr; // its gain, measured as the wait ends
    float lowGain = 0, smallerGain = 0;
};

AutoState g_auto;
ViewQuality g_quality;

float setDistance()
{
    return static_cast<float>(kDrawDistances[std::clamp(M_Settings().video_draw_distance, 0, 3)]);
}

// The steps AUTO may take now (by the settings and what draws).
bool lowAllowed()
{
    const Settings& set = M_Settings();
    return set.video_auto_detail && !set.detailLevel && R_ViewDrawer() != ViewDrawer::Hardware;
}

bool smallerAllowed()
{
    const Settings& set = M_Settings();
    return set.video_auto_smaller && set.video_keep_aspect == kScreenNative &&
           R_ViewDrawer() != ViewDrawer::Hardware;
}

bool nearerAllowed()
{
    return setDistance() > 0 && R_DrawDistanceWorks();
}

void setLow(bool low, const char* why)
{
    if (g_quality.lowDetail == low)
        return;
    g_quality.lowDetail = low;
    I_Printf("auto: detail %s (%s, %.1f fps)\n", low ? "low" : "as set", why, g_auto.fps);
    R_ApplyViewSettings(); // (DETAIL: the view's)
}

void setSmaller(bool smaller, const char* why)
{
    if (g_quality.smaller == smaller)
        return;
    g_quality.smaller = smaller;
    I_Printf("auto: %s (%s, %.1f fps)\n", smaller ? "smaller" : "full size", why, g_auto.fps);
    M_SettingsChanged(SettingGroup::Video); // (the frame's size: when this frame ends)
}

// A step taken or undone: the wait before the next, and its gain measured
// as the wait ends (taken only).
void stepped(std::uint64_t now, float* gain)
{
    g_auto.settle = now + kSettleUs;
    g_auto.before = g_auto.fps;
    g_auto.measuring = gain;
}

// The frame rate there would be without a step that gained `gain`.
float without(float gain)
{
    return g_auto.fps / (gain > 0 ? gain : kGuessedGain);
}

void autoOff()
{
    setLow(false, "auto off");
    setSmaller(false, "auto off");
    g_auto = {};
    g_quality.distance = setDistance();
}

void autoFrame()
{
    const Settings& set = M_Settings();
    const std::uint64_t now = platform::system().microseconds();
    const std::uint64_t took = now - g_auto.last;
    // (Asked twice in a frame, the hardware's view and the software's under
    // a wipe: the frame's again, not a frame of a few ms.)
    if (g_auto.last != 0 && took < 4000)
        return;
    const bool first = g_auto.last == 0;
    g_auto.last = now;
    if (first)
        g_quality.distance = 0; // (AUTO starts from all of it)
    // Steps no longer allowed (a setting, the renderer drawing): undone.
    if (!lowAllowed())
        setLow(false, "not allowed");
    if (!smallerAllowed())
        setSmaller(false, "not allowed");
    if (!nearerAllowed())
        g_quality.distance = 0;
    // A frame over a quarter of a second (a pause, a level loading) says
    // nothing about the frame rate.
    if (first || took == 0 || took > 250000)
        return;
    const float fps = 1e6f / static_cast<float>(took);
    g_auto.fps = g_auto.fps == 0 ? fps : g_auto.fps * 0.9f + fps * 0.1f;
    const bool settled = now >= g_auto.settle;
    if (settled && g_auto.measuring) {
        *g_auto.measuring = std::max(1.0f, g_auto.fps / std::max(g_auto.before, 1.0f));
        g_auto.measuring = nullptr;
    }
    const auto target = static_cast<float>(std::clamp(set.video_auto_fps, 15, 30));
    float& distance = g_quality.distance;
    const float nearest = setDistance();

    if (g_auto.fps < target) {
        if (!settled)
            return; // (the last step's effect still to be seen)
        if (lowAllowed() && !g_quality.lowDetail) {
            stepped(now, &g_auto.lowGain);
            setLow(true, "slow");
        } else if (nearerAllowed() && (distance == 0 || distance > nearest)) {
            // Nearer each frame: by 1.5% just under the frame rate, up to a
            // sixth of the way a frame far under it (9 fps against 25:
            // MEDIUM within half a second).
            const float under = std::min(1.0f, (target - g_auto.fps) / target);
            const float step = std::min(0.17f, 0.015f + 0.25f * under);
            distance = distance == 0 ? kAutoTop : std::max(nearest, distance * (1.0f - step));
        } else if (smallerAllowed() && !g_quality.smaller) {
            stepped(now, &g_auto.smallerGain);
            setSmaller(true, "slow");
        }
        return;
    }
    // Room again: undone the other way round, each only when the frame rate
    // would stay above AUTO's without it (no swinging).
    if (g_quality.smaller) {
        if (settled && without(g_auto.smallerGain) > target * 1.1f) {
            stepped(now, nullptr);
            setSmaller(false, "room");
        }
    } else if (distance != 0) {
        if (g_auto.fps > target * 1.2f) {
            distance *= 1.02f;
            if (distance >= kAutoTop)
                distance = 0;
        }
    } else if (g_quality.lowDetail) {
        if (settled && without(g_auto.lowGain) > target * 1.1f) {
            stepped(now, nullptr);
            setLow(false, "room");
        }
    }
}

} // namespace

PER_GAME(g_auto, g_quality);

const ViewQuality& R_FrameQuality()
{
    if (M_Settings().video_auto)
        autoFrame();
    else
        autoOff();
    return g_quality;
}

const ViewQuality& R_Quality()
{
    return g_quality;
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

std::string R_AutoNow()
{
    std::string now;
    auto add = [&now](const std::string& part) { now += (now.empty() ? "" : ", ") + part; };
    if (g_quality.lowDetail)
        add("DETAIL LOW");
    if (M_Settings().video_auto && g_quality.distance > 0) {
        char away[32];
        std::snprintf(away, sizeof away, "%d AWAY", static_cast<int>(g_quality.distance));
        add(away);
    }
    if (g_quality.smaller)
        add("SMALLER");
    return now;
}

} // namespace engine
