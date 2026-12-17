// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_layout_rows.h"

#include "game/m_settings.h"

namespace engine {

SettingRow M_DescribeLayoutRow(LayoutRow row)
{
    const bool full = M_Settings().screenblocks == kHudFullScreen;
    switch (row) {
    case LayoutRow::Hud:
        return {"HUD", full ? "FULL SCREEN" : "STATUS BAR",
                full ? "THE WHOLE SCREEN, THE NUMBERS OVER IT" : "DOOM'S OWN, UNDER THE VIEW"};
    }
    return {};
}

std::vector<SettingRow> M_DescribeLayoutRows()
{
    std::vector<SettingRow> rows;
    rows.reserve(kLayoutRows);
    for (int i = 0; i < kLayoutRows; ++i)
        rows.push_back(M_DescribeLayoutRow(static_cast<LayoutRow>(i)));
    return rows;
}

void M_ChangeLayoutRow(LayoutRow row, int /*turn*/)
{
    int& blocks = M_EditSettings().screenblocks;
    switch (row) {
    case LayoutRow::Hud:
        blocks = blocks == kHudFullScreen ? kHudStatusBar : kHudFullScreen;
        break;
    }
}

} // namespace engine
