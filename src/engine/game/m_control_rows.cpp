// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_control_rows.h"

#include "game/m_bindings.h"
#include "game/m_settings.h"
#include "render/v_buttons.h"

#include <algorithm>

namespace engine {

namespace {

constexpr int kFirstButton = static_cast<int>(ControlRow::Buttons);

SettingRow describeButton(int button)
{
    SettingRow row{
        std::string(1, V_ButtonChar(V_PadButtonGlyph(button))) + " " + kButtonNames[button],
        M_PadActionName(M_Settings().pad_bindings[button]), "WHAT IT DOES IN PLAY", true};
    if (button == kFixedButton) {
        row.fixed = true;
        row.note = "ALWAYS THE MENU";
    }
    return row;
}

SettingRow describe(int index)
{
    if (index >= kFirstButton)
        return describeButton(index - kFirstButton);
    const Settings& set = M_Settings();
    switch (static_cast<ControlRow>(index)) {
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
    case ControlRow::Preset:
        return {"BUTTONS", M_PadPresetName(), M_PadPresetAbout()};
    case ControlRow::Buttons:
        break;
    }
    return {};
}

} // namespace

std::vector<SettingRow> M_DescribeControlRows()
{
    std::vector<SettingRow> rows;
    rows.reserve(kControlRows);
    for (int i = 0; i < kControlRows; ++i)
        rows.push_back(describe(i));
    return rows;
}

void M_ChangeControlRow(int row, int turn)
{
    if (row >= kFirstButton) {
        M_TurnPadBinding(row - kFirstButton, turn);
        return;
    }
    Settings& set = M_EditSettings();
    const auto step = [turn](int& percent) {
        percent = std::clamp(percent + (turn > 0 ? 10 : -10), 50, 200);
    };
    switch (static_cast<ControlRow>(row)) {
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
    case ControlRow::Preset:
        M_TurnPadPreset(turn);
        break;
    case ControlRow::Buttons:
        break;
    }
}

} // namespace engine
