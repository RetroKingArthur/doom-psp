// SPDX-License-Identifier: GPL-2.0-or-later
//
// A popup: a box in the middle of the screen, the same everywhere (the
// launcher's and the game's): what is behind it dimmed, the box dark with
// a grey edge, its title in gold, a line about it, a line under them; its
// rows, the one being chosen on a bar with its >; a line, its buttons.
// What it holds is each popup's own (V_Popup): rows with their values
// (SettingRow: a name, its value at the right), or a list to choose from
// (choices: the one it is now gold, NOW). Whoever opens it keeps what it
// shows and passes the keys on.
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
    // Under the title ("": rows' popups show the chosen row's note there,
    // a list's none).
    std::string about;
    // Rows (a name, its value at the right: < > unless fixed), or, with no
    // rows, a list to choose from.
    std::vector<SettingRow> rows;
    std::vector<std::string> choices;
    int chosen = 0;            // the row, or the choice, being chosen
    int current = -1;          // a list's: what it is now (gold, NOW); -1 none
    std::vector<V_Hint> hints; // (V_HintRank's order)
    // Its look, each popup's own.
    bool dim = true;    // what is behind it a step darker
    int minWidth = 200; // its width at the least (else as wide as it holds)
};

void V_DrawPopup(const V_Popup& popup, const V_Font& font);

} // namespace engine
