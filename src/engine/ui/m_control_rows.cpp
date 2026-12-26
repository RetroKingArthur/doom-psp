// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_control_rows.h"

#include "game/m_settings.h"

#include <algorithm>
#include <string>

namespace engine {

namespace {

enum
{
    kAlwaysRun,
    kTurnSpeed, // the stick's and the buttons'
    kMoveSpeed, // the stick's
    kDeadZone,  // the stick's push ignored round its centre
    kTurnResponse,
};
static_assert(kKeyBindingsRow == kTurnResponse + 1);
constexpr int kDeadZoneStep = 2, kDeadZoneMost = 50; // (percent)

} // namespace

std::vector<SettingRow> M_DescribeControlRows()
{
    const Settings& set = M_Settings();
    std::vector<SettingRow> rows{
        {"ALWAYS RUN", set.always_run ? "ON" : "OFF",
         set.always_run ? "THE RUN BUTTON WALKS" : "THE RUN BUTTON RUNS"},
        {"TURN SPEED", std::to_string(set.joy_turn_sensitivity) + "%",
         "WITH THE STICK AND THE BUTTONS"},
        {"MOVE SPEED", std::to_string(set.joy_move_sensitivity) + "%", "WITH THE STICK"},
        {"DEAD ZONE", std::to_string(set.joy_dead_zone) + "%",
         "HOW FAR THE STICK MOVES BEFORE IT COUNTS"},
        {"TURN RESPONSE", M_TurnResponseName(set.joy_turn_response),
         set.joy_turn_response == kTurnDirect     ? "THE STICK TURNS AS FAR AS IT IS PUSHED"
         : set.joy_turn_response == kTurnBalanced ? "A LITTLE SLOWER NEAR THE CENTRE"
                                                  : "SLOW NEAR THE CENTRE, FOR AIMING"}};
    SettingRow bindings{"KEY BINDINGS", "", "WHAT EACH BUTTON DOES, AND THE PRESETS"};
    bindings.action = "OPEN";
    rows.push_back(bindings);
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
    else if (row == kDeadZone) {
        set.joy_dead_zone = std::clamp(
            set.joy_dead_zone + (turn > 0 ? kDeadZoneStep : -kDeadZoneStep), 0, kDeadZoneMost);
        M_SettingsChanged(SettingGroup::Controls);
    } else if (row == kTurnResponse)
        set.joy_turn_response =
            (set.joy_turn_response + (turn > 0 ? 1 : kTurnResponses - 1)) % kTurnResponses;
}

} // namespace engine
