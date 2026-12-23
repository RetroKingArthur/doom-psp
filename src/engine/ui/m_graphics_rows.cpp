// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_graphics_rows.h"

#include "game/m_settings.h"
#include "platform/Platform.h"
#include "render/r_quality.h"
#include "render/r_renderer.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <iterator>

namespace engine {

namespace {

enum class GraphicsRow
{
    Screen,       // 4:3, WIDE, FULL
    Smoothing,    // the picture's pixels, as it is scaled up
    Gamma,        // Doom's gamma correction (gammatable): OFF, 1 to 4
    Renderer,     // the 3D view: the graphics hardware's, or Doom's own
    Detail,       // HIGH or LOW: Doom's own renderer's, there while it draws
    FrameRate,    // 35 or 60
    ShowFps,      // the frame rate, on the screen
    DrawDistance, // FULL to NEAR: how far the view goes (AUTO: the nearest it goes)
    Auto,         // OFF, or the frame rate kept (render/r_quality)
    AutoDetail,   // AUTO's DETAIL LOW step, while the software renderer draws
    AutoSmaller,  // AUTO's SMALLER step, at NATIVE while the software renderer draws
};

// AUTO's frame rates (after OFF).
constexpr int kAutoFps[] = {15, 20, 25, 30};

int autoFpsIndex(int fps)
{
    int best = 0;
    for (int i = 0; i < static_cast<int>(std::size(kAutoFps)); ++i)
        if (std::abs(kAutoFps[i] - fps) < std::abs(kAutoFps[best] - fps))
            best = i;
    return best;
}

// The rows of what draws the view now (render/r_renderer: the hardware's
// level too big for the memory is drawn in software, with its DETAIL).
std::vector<GraphicsRow> rowsNow()
{
    std::vector<GraphicsRow> rows{GraphicsRow::Screen, GraphicsRow::Smoothing, GraphicsRow::Gamma,
                                  GraphicsRow::Renderer};
    if (R_ViewDrawer() != ViewDrawer::Hardware)
        rows.push_back(GraphicsRow::Detail);
    rows.insert(rows.end(), {GraphicsRow::FrameRate, GraphicsRow::ShowFps});
    // (Last: the rows above keep their places.)
    if (R_DrawDistanceWorks())
        rows.push_back(GraphicsRow::DrawDistance);
    rows.push_back(GraphicsRow::Auto);
    if (M_Settings().video_auto && R_ViewDrawer() != ViewDrawer::Hardware) {
        rows.push_back(GraphicsRow::AutoDetail);
        if (M_Settings().video_keep_aspect == kScreenNative)
            rows.push_back(GraphicsRow::AutoSmaller);
    }
    return rows;
}

SettingRow describe(GraphicsRow row)
{
    static const char* const kScreens[] = {"FULL", "4:3", "WIDE", "NATIVE"};
    const Settings& set = M_Settings();
    switch (row) {
    case GraphicsRow::Screen:
        return {"SCREEN", kScreens[std::clamp(set.video_keep_aspect, 0, 3)],
                set.video_keep_aspect == kScreenNative
                    ? "THE PSP'S OWN PIXELS: SHARP, NOT SCALED"
                    : "WIDE FILLS IT, 4:3 AS MADE, FULL STRETCHED"};
    case GraphicsRow::Smoothing:
        return {"SMOOTHING", set.video_smooth ? "ON" : "OFF",
                "SOFTER PIXELS AS THE PICTURE IS SCALED UP"};
    case GraphicsRow::Gamma: {
        static const char* const kLevels[] = {"OFF", "1", "2", "3", "4"};
        return {"GAMMA", kLevels[std::clamp(set.usegamma, 0, 4)],
                "BRIGHTENS A DARK SCREEN (A PSP-1000'S)"};
    }
    case GraphicsRow::Renderer: {
        // (What draws, not only what is chosen: a level too big for the
        // hardware's memory is drawn in software, DETAIL below then.)
        if (R_ViewDrawer() == ViewDrawer::SoftwareForMemory)
            return {"RENDERER", "SOFTWARE HERE",
                    "HARDWARE CHOSEN: THIS LEVEL IS TOO BIG FOR ITS MEMORY"};
        const bool hardware = R_HardwareChosen();
        return {"RENDERER", hardware ? "HARDWARE" : "SOFTWARE",
                hardware ? "DRAWN BY THE PSP'S GRAPHICS CHIP: FASTER"
                         : "DRAWN AS DOOM DID: SLOWER"};
    }
    case GraphicsRow::Detail:
        return {"DETAIL", set.detailLevel ? "LOW" : "HIGH", "LOW: WIDER PIXELS, FASTER", true};
    case GraphicsRow::FrameRate:
        return {"FRAME RATE", set.video_interpolate ? "60 FPS" : "35 FPS",
                "60: SMOOTHER MOVEMENT, THE SAME SPEED"};
    case GraphicsRow::ShowFps:
        return {"SHOW FPS", set.video_show_fps ? "ON" : "OFF", "THE FRAME RATE, AT THE TOP RIGHT"};
    case GraphicsRow::DrawDistance: {
        static const char* const kDistances[] = {"FULL", "FAR", "MEDIUM", "NEAR"};
        const int at = std::clamp(set.video_draw_distance, 0, 3);
        const char* note = set.video_auto ? (at == 0 ? "AUTO DRAWS ALL OF IT, NEVER NEARER"
                                                     : "THE NEAREST AUTO DRAWS WHILE SLOW")
                           : at == 0      ? "ALL OF IT, AS DOOM DRAWS IT"
                                          : "FASTER IN BIG AREAS, DARK BEYOND";
        return {"DRAW DISTANCE", kDistances[at], note};
    }
    case GraphicsRow::Auto: {
        if (!set.video_auto)
            return {"AUTO", "OFF", "KEEPS A FRAME RATE: LESS DRAWN WHILE SLOW"};
        const std::string now = R_AutoNow();
        return {"AUTO", std::to_string(kAutoFps[autoFpsIndex(set.video_auto_fps)]) + " FPS",
                now.empty() ? "LESS DRAWN WHILE BELOW IT: NOW ALL OF IT" : "NOW: " + now};
    }
    case GraphicsRow::AutoDetail:
        return {"AUTO DETAIL", set.video_auto_detail ? "YES" : "NO", "LOW DETAIL FIRST WHILE SLOW",
                true};
    case GraphicsRow::AutoSmaller:
        return {"AUTO SMALLER", set.video_auto_smaller ? "YES" : "NO",
                "LAST, WIDE'S SMALLER PICTURE WHILE SLOW", true};
    }
    return {};
}

} // namespace

std::vector<SettingRow> M_DescribeGraphicsRows()
{
    std::vector<SettingRow> rows;
    for (const GraphicsRow row : rowsNow())
        rows.push_back(describe(row));
    return rows;
}

void M_ChangeGraphicsRow(int row, int turn)
{
    Settings& set = M_EditSettings();
    switch (rowsNow()[static_cast<std::size_t>(row)]) {
    case GraphicsRow::Screen: {
        // 4:3, WIDE, NATIVE, FULL in turn (the setting's 1, 2, 3, 0).
        static constexpr int kOrder[] = {1, 2, 3, 0};
        constexpr int kCount = static_cast<int>(std::size(kOrder));
        const auto at = std::find(std::begin(kOrder), std::end(kOrder), set.video_keep_aspect);
        set.video_keep_aspect =
            kOrder[(at - std::begin(kOrder) + (turn > 0 ? 1 : kCount - 1)) % kCount];
        break;
    }
    case GraphicsRow::Smoothing:
        set.video_smooth = !set.video_smooth;
        break;
    case GraphicsRow::Gamma:
        // (OFF to 4, not round: the ends are where it stops.)
        set.usegamma = std::clamp(std::clamp(set.usegamma, 0, 4) + (turn > 0 ? 1 : -1), 0, 4);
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
    case GraphicsRow::ShowFps:
        set.video_show_fps = !set.video_show_fps;
        break;
    case GraphicsRow::DrawDistance:
        // (FULL to NEAR; not round: the ends are where it stops.)
        set.video_draw_distance =
            std::clamp(std::clamp(set.video_draw_distance, 0, 3) + (turn > 0 ? 1 : -1), 0, 3);
        break;
    case GraphicsRow::Auto: {
        // OFF, then its frame rates (not round).
        const int count = static_cast<int>(std::size(kAutoFps));
        const int at = set.video_auto ? autoFpsIndex(set.video_auto_fps) + 1 : 0;
        const int next = std::clamp(at + (turn > 0 ? 1 : -1), 0, count);
        set.video_auto = next > 0;
        if (next > 0)
            set.video_auto_fps = kAutoFps[next - 1];
        break;
    }
    case GraphicsRow::AutoDetail:
        set.video_auto_detail = !set.video_auto_detail;
        break;
    case GraphicsRow::AutoSmaller:
        set.video_auto_smaller = !set.video_auto_smaller;
        break;
    }
    M_SettingsChanged(SettingGroup::Video);
}

} // namespace engine
