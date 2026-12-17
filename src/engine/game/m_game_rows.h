// SPDX-License-Identifier: GPL-2.0-or-later
//
// The settings of playing as rows to choose and change: the launcher's
// SETTINGS (its GAME tab) and the game's settings page.
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

std::vector<SettingRow> M_DescribeGameRows();
constexpr int kMessagesRow = 0;

// A row's (0: the top) value after (turn 1) or before (-1).
void M_ChangeGameRow(int row, int turn);

} // namespace engine
