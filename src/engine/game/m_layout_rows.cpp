// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_layout_rows.h"

#include "game/m_settings.h"

#include <algorithm>

namespace engine {

std::vector<LayoutRow> M_LayoutRows()
{
    std::vector<LayoutRow> rows{LayoutRow::Hud};
    if (M_Settings().screenblocks == kHudFullScreen)
        rows.push_back(LayoutRow::HudSize);
    return rows;
}

SettingRow M_DescribeLayoutRow(LayoutRow row)
{
    const bool full = M_Settings().screenblocks == kHudFullScreen;
    switch (row) {
    case LayoutRow::Hud:
        return {"HUD", full ? "FULL SCREEN" : "STATUS BAR",
                full ? "THE WHOLE SCREEN, THE NUMBERS OVER IT" : "DOOM'S OWN, UNDER THE VIEW"};
    case LayoutRow::HudSize:
        return {"SIZE", std::to_string(M_Settings().hud_size) + "%", "THE NUMBERS AND THEIR ICONS",
                true};
    }
    return {};
}

void M_ChangeLayoutRow(LayoutRow row, int turn)
{
    Settings& set = M_EditSettings();
    switch (row) {
    case LayoutRow::Hud:
        set.screenblocks = set.screenblocks == kHudFullScreen ? kHudStatusBar : kHudFullScreen;
        break;
    case LayoutRow::HudSize:
        set.hud_size = std::clamp(set.hud_size + (turn > 0 ? kHudSizeStep : -kHudSizeStep),
                                  kHudSizeLeast, kHudSizeMost);
        break;
    }
}

} // namespace engine
