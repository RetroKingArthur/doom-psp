// SPDX-License-Identifier: GPL-2.0-or-later
//
// A list to choose from, in a box in the middle of the screen (what is
// behind it dimmed), the same wherever there is one: its title, a line
// about it, the choices, its buttons at its foot. Whoever opens it keeps
// which choice is being chosen and passes the keys on.
//
#pragma once

#include "render/v_buttons.h"
#include "render/v_font.h"

#include <string>
#include <vector>

namespace engine {

struct V_Choices
{
    std::string title;
    std::string about; // under the title (none: no line)
    std::vector<std::string> names;
    int current = -1;          // what it is now (gold, NOW): -1, none of them
    int at = 0;                // being chosen
    std::vector<V_Hint> hints; // (V_HintRank's order)
};

void V_DrawChoices(const V_Choices& choices, const V_Font& font);

} // namespace engine
