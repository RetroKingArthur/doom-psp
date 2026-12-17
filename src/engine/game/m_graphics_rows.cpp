// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_graphics_rows.h"

#include "game/m_settings.h"
#include "platform/Platform.h"

#include <algorithm>
#include <iterator>

namespace engine {

namespace {

// (Without the graphics hardware's, as in the host build, it stays at
// SOFTWARE.)
bool hardwareDraws()
{
    return platform::renderer3d() && M_Settings().video_hardware;
}

} // namespace

std::vector<GraphicsRow> M_GraphicsRows()
{
    std::vector<GraphicsRow> rows{GraphicsRow::Screen, GraphicsRow::Smoothing,
                                  GraphicsRow::Renderer};
    if (!hardwareDraws())
        rows.push_back(GraphicsRow::Detail);
    rows.insert(rows.end(), {GraphicsRow::FrameRate, GraphicsRow::Crosshair, GraphicsRow::ShowFps});
    return rows;
}

SettingRow M_DescribeGraphicsRow(GraphicsRow row)
{
    static const char* const kScreens[] = {"FULL", "4:3", "WIDE"};
    const Settings& set = M_Settings();
    switch (row) {
    case GraphicsRow::Screen:
        return {"SCREEN", kScreens[std::clamp(set.video_keep_aspect, 0, 2)],
                "WIDE FILLS IT, 4:3 AS MADE, FULL STRETCHED"};
    case GraphicsRow::Smoothing:
        return {"SMOOTHING", set.video_smooth ? "ON" : "OFF",
                "SOFTER PIXELS AS THE PICTURE IS SCALED UP"};
    case GraphicsRow::Renderer: {
        const bool hardware = hardwareDraws();
        return {"RENDERER", hardware ? "HARDWARE" : "SOFTWARE",
                hardware ? "DRAWN BY THE PSP'S GRAPHICS CHIP: FASTER"
                         : "DRAWN AS DOOM DID: SLOWER"};
    }
    case GraphicsRow::Detail:
        return {"DETAIL", set.detailLevel ? "LOW" : "HIGH", "LOW: WIDER PIXELS, FASTER", true};
    case GraphicsRow::FrameRate:
        return {"FRAME RATE", set.video_interpolate ? "60 FPS" : "35 FPS",
                "60: SMOOTHER MOVEMENT, THE SAME SPEED"};
    case GraphicsRow::Crosshair:
        return {"CROSSHAIR", M_CrosshairName(set.video_crosshair),
                "A MARK WHERE YOU AIM: OFF, OR ITS COLOUR"};
    case GraphicsRow::ShowFps:
        return {"SHOW FPS", set.video_show_fps ? "ON" : "OFF", "THE FRAME RATE, AT THE TOP RIGHT"};
    }
    return {};
}

void M_ChangeGraphicsRow(GraphicsRow row, int turn)
{
    Settings& set = M_EditSettings();
    switch (row) {
    case GraphicsRow::Screen: {
        // 4:3, WIDE, FULL in turn (the setting's 1, 2, 0).
        static constexpr int kOrder[] = {1, 2, 0};
        const auto at = std::find(std::begin(kOrder), std::end(kOrder), set.video_keep_aspect);
        set.video_keep_aspect = kOrder[(at - std::begin(kOrder) + (turn > 0 ? 1 : 2)) % 3];
        break;
    }
    case GraphicsRow::Smoothing:
        set.video_smooth = !set.video_smooth;
        break;
    case GraphicsRow::Renderer:
        set.video_hardware = !set.video_hardware;
        break;
    case GraphicsRow::Detail:
        set.detailLevel = !set.detailLevel;
        break;
    case GraphicsRow::FrameRate:
        set.video_interpolate = !set.video_interpolate;
        break;
    case GraphicsRow::Crosshair:
        set.video_crosshair =
            (set.video_crosshair + (turn > 0 ? 1 : kCrosshairChoices - 1)) % kCrosshairChoices;
        break;
    case GraphicsRow::ShowFps:
        set.video_show_fps = !set.video_show_fps;
        break;
    }
}

} // namespace engine
