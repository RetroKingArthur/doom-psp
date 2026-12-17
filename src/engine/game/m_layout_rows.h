// SPDX-License-Identifier: GPL-2.0-or-later
//
// The layout's settings as rows to choose and change, for the game's
// settings page: what is where on the screen.
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

enum class LayoutRow
{
    Hud,     // the status bar, or the whole screen with its data over the view,
             // in the corners or in one line
    HudSize, // that data's, there while it shows
    HudFace, // the status bar's face with it, or not; as the size
};

// The rows there are now, from the top.
std::vector<LayoutRow> M_LayoutRows();

// The size the data is drawn at, in percent: hud_size, as far as it fits.
int M_HudSize();

SettingRow M_DescribeLayoutRow(LayoutRow row);

// The value after (turn 1) or before (-1). (In a game it shows once
// R_SetViewSize has run.)
void M_ChangeLayoutRow(LayoutRow row, int turn);

} // namespace engine
