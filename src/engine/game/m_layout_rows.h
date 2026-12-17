// SPDX-License-Identifier: GPL-2.0-or-later
//
// The layout's settings as rows to choose and change, what is where on the
// screen: the launcher's SETTINGS (its LAYOUT tab) and the game's settings
// page.
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

// The size the data is drawn at, in percent: hud_size, as far as it fits.
int M_HudSize();

// The rows there are now, from the top.
std::vector<SettingRow> M_DescribeLayoutRows();

// A row's (0: the top) value after (turn 1) or before (-1). (In a game it
// shows once R_SetViewSize has run.)
void M_ChangeLayoutRow(int row, int turn);

} // namespace engine
