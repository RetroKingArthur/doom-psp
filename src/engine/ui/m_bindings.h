// SPDX-License-Identifier: GPL-2.0-or-later
//
// KEY BINDINGS: what each of the PSP's buttons does in play, and the
// presets that set them all at once: for the launcher's screen and the
// game's settings page (m_control_rows).
//
#pragma once

#include "ui/m_setting_row.h"
#include "platform/Platform.h"

#include <string>
#include <vector>

namespace engine {

// The PSP's buttons, in PadButton order. Start stays the menu: the game's
// menu can always be reached.
constexpr const char* kButtonNames[platform::kPadButtonCount] = {
    "UP",     "DOWN",     "LEFT", "RIGHT", "CROSS", "CIRCLE",
    "SQUARE", "TRIANGLE", "L",    "R",     "START", "SELECT"};

// The rows, from the top: PRESET (every button and the stick at once), STICK,
// each button, WEAPON SELECT (the button that, held, has L and R choose a
// weapon); what changes one (0: the top), to the value after (turn 1) or
// before (-1).
std::vector<SettingRow> M_DescribeBindingRows();
void M_ChangeBindingRow(int row, int turn);

// A row's choices, what its list shows (none: START's, it cannot change),
// and the one it is now (-1: none of them: CUSTOM's buttons, OTHER KEY).
struct BindingChoices
{
    std::vector<std::string> names;
    int current = -1;
};
BindingChoices M_BindingChoices(int row);
// The row set to its choice `choice` (an index of M_BindingChoices' names).
void M_ChooseBinding(int row, int choice);

// The name of what a button's key does ("OTHER KEY": one from default.cfg
// that is none a button can be given here).
const char* M_PadActionName(int key);
// The preset the buttons and the stick are, or CUSTOM: your own.
const char* M_PadPresetName();

} // namespace engine
