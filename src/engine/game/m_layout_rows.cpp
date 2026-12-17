// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_layout_rows.h"

#include "game/m_settings.h"

#include <algorithm>

namespace engine {

namespace {

// screenblocks: 10 fills the width over the status bar, 11 the whole screen.
constexpr int kSmallest = 3, kOverStatusBar = 10, kWhole = 11;

} // namespace

SettingRow M_DescribeLayoutRow(LayoutRow row)
{
    const int blocks = M_Settings().screenblocks;
    switch (row) {
    case LayoutRow::ScreenSize:
        return {"SCREEN SIZE", std::to_string(blocks - kSmallest + 1),
                blocks == kWhole           ? "THE WHOLE SCREEN, NO STATUS BAR"
                : blocks == kOverStatusBar ? "DOWN TO THE STATUS BAR"
                                           : "SMALLER, WITH A BORDER ROUND IT"};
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

void M_ChangeLayoutRow(LayoutRow row, int turn)
{
    int& blocks = M_EditSettings().screenblocks;
    switch (row) {
    case LayoutRow::ScreenSize:
        blocks = std::clamp(blocks + (turn > 0 ? 1 : -1), kSmallest, kWhole);
        break;
    }
}

} // namespace engine
