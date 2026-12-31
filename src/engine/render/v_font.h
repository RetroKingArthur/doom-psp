// SPDX-License-Identifier: GPL-2.0-or-later
//
// How a screen writes its text, for the parts every screen shares (its tabs,
// v_tabs; its bottom, v_footer): the launcher in the font chosen there, a
// game in its own.
//
#pragma once

#include "core/doomtype.h"

#include <functional>
#include <string>

namespace engine {

enum class V_Tone
{
    Grey,
    Warn, // (the font's own red)
    Gold,
    White,
    Dim, // (grey, darker: what is not chosen, beside what is)
};

struct V_Font
{
    const byte* playpal; // what the frame is shown with (768 bytes)
    std::function<int(const std::string& text)> width;
    // (x, y: its top-left, in the frame's pixels)
    std::function<void(int x, int y, const std::string& text, V_Tone tone)> draw;
    // Each colour to its darkened one, for what is greyed out; null: it is
    // drawn as the rest.
    const byte* dark = nullptr;
};

// Cut to fit `room` pixels, with "..." when shortened.
std::string V_FitText(const V_Font& font, std::string text, int room);

} // namespace engine
