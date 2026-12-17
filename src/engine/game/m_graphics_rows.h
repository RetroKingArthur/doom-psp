// SPDX-License-Identifier: GPL-2.0-or-later
//
// The graphics settings as rows to choose and change: the launcher's SETTINGS
// (its GRAPHICS tab) and the game's settings page show the same ones.
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

// The rows there are now, from the top.
std::vector<SettingRow> M_DescribeGraphicsRows();

// A row's (0: the top) value after (turn 1) or before (-1). (In a game it shows once
// I_ApplyVideoOptions and R_SetViewSize have run; the launcher has no need: a game starts with
// it.)
void M_ChangeGraphicsRow(int row, int turn);

} // namespace engine
