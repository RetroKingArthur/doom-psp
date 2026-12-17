// SPDX-License-Identifier: GPL-2.0-or-later
//
// The graphics settings as rows to choose and change: the launcher's SETTINGS
// (its GRAPHICS tab) and the game's settings page show the same ones.
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

enum class GraphicsRow
{
    Screen,    // 4:3, WIDE, FULL
    Smoothing, // the picture's pixels, as it is scaled up
    Renderer,  // the 3D view: the graphics hardware's, or Doom's own
    Detail,    // HIGH or LOW: Doom's own renderer's, there while it draws
    FrameRate, // 35 or 60
    Crosshair, // OFF, or its colour
    ShowFps,   // the frame rate, on the screen
};

// The rows there are now, from the top.
std::vector<GraphicsRow> M_GraphicsRows();

SettingRow M_DescribeGraphicsRow(GraphicsRow row);

// The value after (turn 1) or before (-1). (In a game it shows once
// I_ApplyVideoOptions and R_SetViewSize have run; the launcher has no need: a game starts with
// it.)
void M_ChangeGraphicsRow(GraphicsRow row, int turn);

} // namespace engine
