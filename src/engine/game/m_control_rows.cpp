// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_control_rows.h"

#include "game/m_bindings.h"
#include "game/m_settings.h"

#include <algorithm>
#include <string>

namespace engine {

namespace {

// The rows before the bindings'.
enum
{
    kAlwaysRun,
    kTurnSpeed, // the stick's and the buttons'
    kMoveSpeed, // the stick's
    kBindings
};

} // namespace

std::vector<SettingRow> M_DescribeControlRows()
{
    const Settings& set = M_Settings();
    std::vector<SettingRow> rows{
        {"ALWAYS RUN", set.always_run ? "ON" : "OFF",
         set.always_run ? "THE RUN BUTTON WALKS" : "THE RUN BUTTON RUNS"},
        {"TURN SPEED", std::to_string(set.joy_turn_sensitivity) + "%",
         "WITH THE STICK AND THE BUTTONS"},
        {"MOVE SPEED", std::to_string(set.joy_move_sensitivity) + "%", "WITH THE STICK"}};
    const std::vector<SettingRow> bindings = M_DescribeBindingRows();
    rows.insert(rows.end(), bindings.begin(), bindings.end());
    return rows;
}

void M_ChangeControlRow(int row, int turn)
{
    Settings& set = M_EditSettings();
    const auto step = [turn](int& percent) {
        percent = std::clamp(percent + (turn > 0 ? 10 : -10), 50, 200);
    };
    if (row == kAlwaysRun)
        set.always_run = !set.always_run;
    else if (row == kTurnSpeed)
        step(set.joy_turn_sensitivity);
    else if (row == kMoveSpeed)
        step(set.joy_move_sensitivity);
    else
        M_ChangeBindingRow(row - kBindings, turn);
}

} // namespace engine
