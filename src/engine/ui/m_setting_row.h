// SPDX-License-Identifier: GPL-2.0-or-later
//
// A setting as a row to choose and change, as the launcher's SETTINGS and the
// game's settings page both show it (m_graphics_rows, m_sound_rows,
// m_control_rows, m_layout_rows).
//
#pragma once

#include <string>

namespace engine {

struct SettingRow
{
    std::string name, value;
    std::string note; // what it is, for the bottom line
    bool sub = false; // (one of the row above's: set in)
    // Something to do: the confirm button's hint (with a value, or none).
    std::string action;
    bool fixed = false;  // (its value cannot be changed)
    bool listed = false; // (its value chosen from a list: shown without < >)
};

} // namespace engine
