// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_layout_rows.h"

#include "core/doomdef.h"
#include "game/m_settings.h"

#include <algorithm>

namespace engine {

namespace {

// HUD's choices in turn: the status bar, the corners, the line.
int hudChosen()
{
    const Settings& set = M_Settings();
    return set.screenblocks != kHudFullScreen ? 0 : set.hud_style == kHudLine ? 2 : 1;
}

// (On the classic width a larger line would run into its face, or its halves
// into each other.)
int hudSizeMost()
{
    const Settings& set = M_Settings();
    if (set.hud_style != kHudLine || SCREENWIDTH > ORIGWIDTH)
        return kHudSizeMost;
    return set.hud_face ? 100 : 125;
}

} // namespace

int M_HudSize()
{
    return std::min(M_Settings().hud_size, hudSizeMost());
}

std::vector<LayoutRow> M_LayoutRows()
{
    std::vector<LayoutRow> rows{LayoutRow::Hud};
    if (M_Settings().screenblocks == kHudFullScreen)
        rows.insert(rows.end(), {LayoutRow::HudSize, LayoutRow::HudFace});
    return rows;
}

SettingRow M_DescribeLayoutRow(LayoutRow row)
{
    switch (row) {
    case LayoutRow::Hud: {
        static const SettingRow kHuds[] = {
            {"HUD", "STATUS BAR", "DOOM'S OWN, UNDER THE VIEW"},
            {"HUD", "CORNERS", "THE WHOLE SCREEN, THE NUMBERS OVER IT"},
            {"HUD", "ONE LINE", "THE WHOLE SCREEN, THE NUMBERS IN A LINE"}};
        return kHuds[hudChosen()];
    }
    case LayoutRow::HudSize:
        return {"SIZE", std::to_string(M_HudSize()) + "%", "THE NUMBERS AND THEIR ICONS", true};
    case LayoutRow::HudFace:
        return {"FACE", M_Settings().hud_face ? "ON" : "OFF", "DOOMGUY'S, AT THE BOTTOM", true};
    }
    return {};
}

void M_ChangeLayoutRow(LayoutRow row, int turn)
{
    Settings& set = M_EditSettings();
    switch (row) {
    case LayoutRow::Hud: {
        const int next = (hudChosen() + (turn > 0 ? 1 : 2)) % 3;
        set.screenblocks = next ? kHudFullScreen : kHudStatusBar;
        if (next)
            set.hud_style = next == 1 ? kHudCorners : kHudLine;
        break;
    }
    case LayoutRow::HudSize:
        set.hud_size = std::clamp(M_HudSize() + (turn > 0 ? kHudSizeStep : -kHudSizeStep),
                                  kHudSizeLeast, hudSizeMost());
        break;
    case LayoutRow::HudFace:
        set.hud_face = !set.hud_face;
        break;
    }
}

} // namespace engine
