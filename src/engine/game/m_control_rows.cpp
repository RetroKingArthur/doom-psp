// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_control_rows.h"

#include "game/m_settings.h"

#include <algorithm>

namespace engine {

SettingRow M_DescribeControlRow(ControlRow row)
{
    const Settings& set = M_Settings();
    switch (row) {
    case ControlRow::AlwaysRun:
        return {"ALWAYS RUN", set.always_run ? "ON" : "OFF",
                set.always_run ? "THE RUN BUTTON WALKS" : "THE RUN BUTTON RUNS"};
    case ControlRow::Stick:
        return {"STICK", M_StickName(set.joy_stick_mode), "WHAT ITS LEFT AND RIGHT DO"};
    case ControlRow::TurnSpeed:
        return {"TURN SPEED", std::to_string(set.joy_turn_sensitivity) + "%",
                "WITH THE STICK AND THE BUTTONS"};
    case ControlRow::MoveSpeed:
        return {"MOVE SPEED", std::to_string(set.joy_move_sensitivity) + "%", "WITH THE STICK"};
    }
    return {};
}

std::vector<SettingRow> M_DescribeControlRows()
{
    std::vector<SettingRow> rows;
    rows.reserve(kControlRows);
    for (int i = 0; i < kControlRows; ++i)
        rows.push_back(M_DescribeControlRow(static_cast<ControlRow>(i)));
    return rows;
}

void M_ChangeControlRow(ControlRow row, int turn)
{
    Settings& set = M_EditSettings();
    const auto step = [turn](int& percent) {
        percent = std::clamp(percent + (turn > 0 ? 10 : -10), 50, 200);
    };
    switch (row) {
    case ControlRow::AlwaysRun:
        set.always_run = !set.always_run;
        break;
    case ControlRow::Stick:
        set.joy_stick_mode =
            (set.joy_stick_mode + (turn > 0 ? 1 : kStickChoices - 1)) % kStickChoices;
        break;
    case ControlRow::TurnSpeed:
        step(set.joy_turn_sensitivity);
        break;
    case ControlRow::MoveSpeed:
        step(set.joy_move_sensitivity);
        break;
    }
}

} // namespace engine
