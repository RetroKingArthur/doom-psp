// SPDX-License-Identifier: GPL-2.0-or-later
//
// A popup: a box over a screen, the same wherever there is one: its title,
// a line about it, its rows (SettingRow: chosen and changed as a list's) and
// its buttons at its foot. Whoever opens it keeps what it shows and passes
// the keys on.
//
#pragma once

#include "render/v_buttons.h"
#include "render/v_font.h"
#include "ui/m_setting_row.h"

#include <string>
#include <vector>

namespace engine {

struct V_Popup
{
    std::string title;
    std::string about; // under the title (the chosen row's note, if empty)
    std::vector<SettingRow> rows;
    int chosen = 0;
    std::vector<V_Hint> hints; // (V_HintRank's order)
};

void V_DrawPopup(const V_Popup& popup, const V_Font& font);

} // namespace engine
