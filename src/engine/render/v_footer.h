// SPDX-License-Identifier: GPL-2.0-or-later
//
// The bottom of a screen, the same on every screen, the launcher's and the
// game's: a note, and below it the buttons and what each does there.
//
#pragma once

#include "render/v_buttons.h"
#include "render/v_font.h"

#include <string>
#include <vector>

namespace engine {

// The buttons from the left in V_HintRank's order (Cross, Square, Triangle,
// Circle), START and SELECT at the right (or `instead`, in gold: what stops
// a game playing); kHintEdge from both sides, closer together when full.
struct V_Footer
{
    std::string note;
    V_Tone tone = V_Tone::Grey; // (the note's)
    std::vector<V_Hint> hints;
    std::string instead;
    V_Hint noteRight{PadGlyph::Select, ""}; // (at the note's right)
    // Said in grey at the note's right when noteRight is not (the game list:
    // the version).
    std::string corner;
    // In gold at the corner's left, while it is shown (the game list: a
    // newer version out).
    std::string cornerNews;
};
void V_DrawFooter(const V_Footer& footer, const V_Font& font);

} // namespace engine
