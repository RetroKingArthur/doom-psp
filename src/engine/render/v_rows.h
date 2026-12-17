// SPDX-License-Identifier: GPL-2.0-or-later
//
// A list of settings (SettingRow), the same wherever there is one: the
// launcher's SETTINGS and KEY BINDINGS, the game's settings page. The rows
// are made once too, by what they are about (m_graphics_rows, m_sound_rows,
// m_control_rows, m_bindings, m_layout_rows): a screen asks for them, draws
// them here and passes a change on.
//
#pragma once

#include "game/m_setting_row.h"
#include "render/v_font.h"

#include <vector>

namespace engine {

// The rows from `top` down to the footer's note (v_footer), the one chosen
// white, each value at the right; when they are more than fit, scrolled to
// the one chosen, with a bar at the right edge.
void V_DrawSettingRows(const std::vector<SettingRow>& rows, int chosen, int top,
                       const V_Font& font);

} // namespace engine
