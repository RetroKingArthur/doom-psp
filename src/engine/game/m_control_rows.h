// SPDX-License-Identifier: GPL-2.0-or-later
//
// The controls' settings as rows to choose and change, for the game's
// settings page (the buttons' are in the launcher's KEY BINDINGS).
//
#pragma once

#include "game/m_setting_row.h"

#include <vector>

namespace engine {

enum class ControlRow
{
    AlwaysRun,
    Stick,     // what its left and right do, or nothing
    TurnSpeed, // the stick's and the buttons'
    MoveSpeed, // the stick's
};
constexpr int kControlRows = static_cast<int>(ControlRow::MoveSpeed) + 1;

SettingRow M_DescribeControlRow(ControlRow row);
// All of them, from the top (ControlRow's order).
std::vector<SettingRow> M_DescribeControlRows();

// The value after (turn 1) or before (-1).
void M_ChangeControlRow(ControlRow row, int turn);

} // namespace engine
