// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_graphics_rows.h"

#include "game/m_settings.h"
#include "platform/Platform.h"
#include "render/r_distance.h"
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
    DrawDistance, // FULL to NEAR, AUTO: how far the hardware view goes (where it can)
    AutoBelow,    // AUTO's: the frame rate it keeps
    AutoDownTo,   // AUTO's: how near it may draw
};

// AUTO BELOW's frame rates.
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
    if (R_DrawDistanceWorks()) {
        rows.push_back(GraphicsRow::DrawDistance);
        if (M_Settings().video_draw_distance == 4)
            rows.insert(rows.end(), {GraphicsRow::AutoBelow, GraphicsRow::AutoDownTo});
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
        const bool hardware = R_HardwareChosen();
        return {"RENDERER", hardware ? "HARDWARE" : "SOFTWARE",
                R_ViewDrawer() == ViewDrawer::SoftwareForMemory
                    ? "THIS LEVEL IN SOFTWARE: TOO BIG FOR THE MEMORY"
                : hardware ? "DRAWN BY THE PSP'S GRAPHICS CHIP: FASTER"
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
        static const char* const kDistances[] = {"FULL", "FAR", "MEDIUM", "NEAR", "AUTO"};
        static const char* const kNotes[] = {
            "ALL OF IT, AS DOOM DRAWS IT", "FASTER IN BIG AREAS, DARK BEYOND",
            "FASTER IN BIG AREAS, DARK BEYOND", "FASTER IN BIG AREAS, DARK BEYOND",
            "NEARER ONLY WHILE THE FRAME RATE IS LOW"};
        const int at = std::clamp(set.video_draw_distance, 0, 4);
        return {"DRAW DISTANCE", kDistances[at], kNotes[at]};
    }
    case GraphicsRow::AutoBelow:
        return {"AUTO BELOW", std::to_string(kAutoFps[autoFpsIndex(set.video_auto_fps)]) + " FPS",
                "NEARER WHEN THE FRAME RATE FALLS UNDER IT", true};
    case GraphicsRow::AutoDownTo: {
        static const char* const kLimits[] = {"FAR", "MEDIUM", "NEAR"};
        return {"AUTO DOWN TO", kLimits[std::clamp(set.video_auto_limit, 1, 3) - 1],
                "THE NEAREST IT MAY GO", true};
    }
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
        // (FULL to NEAR, then AUTO; not round: the ends are where it stops.)
        set.video_draw_distance =
            std::clamp(std::clamp(set.video_draw_distance, 0, 4) + (turn > 0 ? 1 : -1), 0, 4);
        break;
    case GraphicsRow::AutoBelow: {
        const int at = autoFpsIndex(set.video_auto_fps) + (turn > 0 ? 1 : -1);
        set.video_auto_fps = kAutoFps[std::clamp(at, 0, static_cast<int>(std::size(kAutoFps)) - 1)];
        break;
    }
    case GraphicsRow::AutoDownTo:
        set.video_auto_limit =
            std::clamp(std::clamp(set.video_auto_limit, 1, 3) + (turn > 0 ? 1 : -1), 1, 3);
        break;
    }
    M_SettingsChanged(SettingGroup::Video);
}

} // namespace engine
