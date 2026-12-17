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
    Hud, // the status bar, or the whole screen with its data over the view
};
constexpr int kLayoutRows = static_cast<int>(LayoutRow::Hud) + 1;

SettingRow M_DescribeLayoutRow(LayoutRow row);
// All of them, from the top (LayoutRow's order).
std::vector<SettingRow> M_DescribeLayoutRows();

// The value after (turn 1) or before (-1). (In a game it shows once
// R_SetViewSize has run.)
void M_ChangeLayoutRow(LayoutRow row, int turn);

} // namespace engine
