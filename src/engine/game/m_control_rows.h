// SPDX-License-Identifier: GPL-2.0-or-later
//
// The controls' settings as rows to choose and change, for the game's
// settings page: how the player moves, then the launcher's KEY BINDINGS
// (m_bindings).
//
#pragma once

#include "game/m_setting_row.h"
#include "platform/Platform.h"

#include <vector>

namespace engine {

enum class ControlRow
{
    AlwaysRun,
    Stick,     // what its left and right do, or nothing
    TurnSpeed, // the stick's and the buttons'
    MoveSpeed, // the stick's
    Preset,    // every button and the stick at once
    Buttons,   // the first of the pad's buttons, in their order
};
constexpr int kControlRows = static_cast<int>(ControlRow::Buttons) + platform::kPadButtonCount;

// All of them, from the top (ControlRow's order).
std::vector<SettingRow> M_DescribeControlRows();

// A row's (0: the top) value after (turn 1) or before (-1).
void M_ChangeControlRow(int row, int turn);

} // namespace engine
