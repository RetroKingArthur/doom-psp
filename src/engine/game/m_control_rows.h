// SPDX-License-Identifier: GPL-2.0-or-later
//
// The controls' settings as rows to choose and change, for the game's
// settings page: how fast the player moves and turns, then KEY BINDINGS'
// (m_bindings).
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

std::vector<SettingRow> M_DescribeControlRows();

// A row's (0: the top) value after (turn 1) or before (-1).
void M_ChangeControlRow(int row, int turn);

} // namespace engine
