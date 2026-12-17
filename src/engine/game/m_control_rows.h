// SPDX-License-Identifier: GPL-2.0-or-later
//
// The controls' settings as rows to choose and change: the launcher's
// SETTINGS (its CONTROLS tab) and the game's settings page. KEY BINDINGS is
// one to open: its own list (m_bindings), by whoever shows these.
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

std::vector<SettingRow> M_DescribeControlRows();
constexpr int kKeyBindingsRow = 3;

// A row's (0: the top) value after (turn 1) or before (-1).
void M_ChangeControlRow(int row, int turn);

} // namespace engine
