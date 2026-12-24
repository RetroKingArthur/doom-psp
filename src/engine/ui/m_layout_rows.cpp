// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_layout_rows.h"

#include "game/m_settings.h"
#include "ui/hud_layout.h"

#include <algorithm>

namespace engine {

namespace {

enum class LayoutRow
{
    Hud,      // the status bar, or the whole screen with its data over the view,
              // in the corners or in one line, or nothing over it
    ViewSize, // with the status bar: the view, smaller in Doom's border
    HudSize,  // that data's, there while it shows
    HudFace,  // the status bar's face with it, or not; as the size
    Minimap,  // the automap in a corner of the view, or not
    MapSize,  // its size and shape, while it shows
    MapShape,
    MapZoom,
    Messages,       // what you pick up, shown at the top left
    Crosshair,      // OFF, or its colour
    CrosshairShape, // its shape, while there is one
};


// (On the classic width a larger line would run into its face, or its halves
// into each other.)
int hudSizeMost()
{
    const Settings& set = M_Settings();
    if (set.hud_style != kHudLine || set.video_keep_aspect >= kScreenWide)
        return kHudSizeMost;
    return set.hud_face ? 100 : 125;
}

std::vector<LayoutRow> rowsNow()
{
    std::vector<LayoutRow> rows{LayoutRow::Hud};
    if (M_Settings().screenblocks != kHudFullScreen)
        rows.push_back(LayoutRow::ViewSize);
    if (HUD_IsOurs(HUD_Kind())) // (SIZE and FACE: ours, not THE WAD'S)
        rows.insert(rows.end(), {LayoutRow::HudSize, LayoutRow::HudFace});
    rows.push_back(LayoutRow::Minimap);
    if (M_Settings().minimap != kMinimapOff)
        rows.insert(rows.end(), {LayoutRow::MapSize, LayoutRow::MapShape, LayoutRow::MapZoom});
    rows.insert(rows.end(), {LayoutRow::Messages, LayoutRow::Crosshair});
    if (M_Settings().video_crosshair > 0)
        rows.push_back(LayoutRow::CrosshairShape);
    return rows;
}

SettingRow describe(LayoutRow row)
{
    switch (row) {
    case LayoutRow::Hud: {
        // (HudKind's order.)
        static const SettingRow kHuds[] = {
            {"HUD", "STATUS BAR", "UNDER THE VIEW: DOOM'S, OR THE WAD'S OWN"},
            {"HUD", "CORNERS", "THE WHOLE SCREEN, THE NUMBERS OVER IT"},
            {"HUD", "ONE LINE", "THE WHOLE SCREEN, THE NUMBERS IN A LINE"},
            {"HUD", "NONE", "THE WHOLE SCREEN, ONLY THE WEAPON"},
            {"HUD", "THE WAD'S", "THE WHOLE SCREEN, THE WAD'S OWN HUD"}};
        return kHuds[static_cast<int>(HUD_Kind())];
    }
    case LayoutRow::ViewSize: {
        const int size = std::clamp(M_Settings().screenblocks, kViewSizeLeast, kHudStatusBar);
        return {"SIZE", size == kHudStatusBar ? "FULL" : std::to_string(size) + " OF 10",
                "THE VIEW, SMALLER IN DOOM'S BORDER", true};
    }
    case LayoutRow::HudSize:
        return {"SIZE", std::to_string(M_HudSize()) + "%", "THE NUMBERS AND THEIR ICONS", true};
    case LayoutRow::HudFace:
        return {"FACE", M_Settings().hud_face ? "ON" : "OFF", "DOOMGUY'S, AT THE BOTTOM", true};
    case LayoutRow::Minimap: {
        static const char* const kCorners[] = {"OFF", "LEFT", "RIGHT"};
        return {"MINIMAP", kCorners[std::clamp(M_Settings().minimap, 0, 2)],
                "THE AUTOMAP, IN A CORNER AT THE TOP"};
    }
    case LayoutRow::MapSize: {
        static const char* const kSizes[] = {"SMALL", "MEDIUM", "LARGE"};
        return {"SIZE", kSizes[std::clamp(M_Settings().minimap_size, 0, 2)],
                "HOW MUCH OF THE MAP IT SHOWS", true};
    }
    case LayoutRow::MapShape:
        return {"SHAPE", M_Settings().minimap_shape == kMinimapCircle ? "CIRCLE" : "SQUARE",
                "A SQUARE OR A CIRCLE", true};
    case LayoutRow::MapZoom: {
        static const char* const kZooms[] = {"NEAR", "MEDIUM", "FAR"};
        return {"ZOOM", kZooms[std::clamp(M_Settings().minimap_zoom, 0, 2)],
                "FAR: MORE OF THE LEVEL AROUND YOU", true};
    }
    case LayoutRow::Messages:
        return {"MESSAGES", M_Settings().showMessages ? "ON" : "OFF",
                "WHAT YOU PICK UP, AT THE TOP LEFT"};
    case LayoutRow::Crosshair:
        return {"CROSSHAIR", M_CrosshairName(M_Settings().video_crosshair),
                "A MARK WHERE YOU AIM: OFF, OR ITS COLOUR"};
    case LayoutRow::CrosshairShape:
        return {"SHAPE", M_CrosshairShapeName(M_Settings().video_crosshair_shape), "THE MARK'S",
                true};
    }
    return {};
}

} // namespace

int M_HudSize()
{
    return std::min(M_Settings().hud_size, hudSizeMost());
}

bool M_LayoutRowIsMessages(int row)
{
    return rowsNow()[static_cast<std::size_t>(row)] == LayoutRow::Messages;
}

std::vector<SettingRow> M_DescribeLayoutRows()
{
    std::vector<SettingRow> rows;
    for (const LayoutRow row : rowsNow())
        rows.push_back(describe(row));
    return rows;
}

void M_ChangeLayoutRow(int row, int turn)
{
    Settings& set = M_EditSettings();
    switch (rowsNow()[static_cast<std::size_t>(row)]) {
    case LayoutRow::Hud: {
        // (In turn round HUD_Choices: THE WAD'S while the game has one.)
        const std::vector<HudKind> choices = HUD_Choices();
        const int count = static_cast<int>(choices.size());
        const auto at = std::find(choices.begin(), choices.end(), HUD_Kind());
        const int now = at == choices.end() ? 0 : static_cast<int>(at - choices.begin());
        HUD_Choose(choices[static_cast<std::size_t>((now + (turn > 0 ? 1 : count - 1)) % count)]);
        break;
    }
    case LayoutRow::ViewSize:
        set.screenblocks = std::clamp(std::clamp(set.screenblocks, kViewSizeLeast, kHudStatusBar) +
                                          (turn > 0 ? 1 : -1),
                                      kViewSizeLeast, kHudStatusBar);
        break;
    case LayoutRow::HudSize:
        set.hud_size = std::clamp(M_HudSize() + (turn > 0 ? kHudSizeStep : -kHudSizeStep),
                                  kHudSizeLeast, hudSizeMost());
        break;
    case LayoutRow::HudFace:
        set.hud_face = !set.hud_face;
        break;
    case LayoutRow::Minimap:
        set.minimap = (set.minimap + (turn > 0 ? 1 : 2)) % 3;
        break;
    case LayoutRow::MapSize:
        set.minimap_size = std::clamp(set.minimap_size + (turn > 0 ? 1 : -1), 0, 2);
        break;
    case LayoutRow::MapShape:
        set.minimap_shape = set.minimap_shape == kMinimapCircle ? kMinimapSquare : kMinimapCircle;
        break;
    case LayoutRow::MapZoom:
        set.minimap_zoom = std::clamp(set.minimap_zoom + (turn > 0 ? 1 : -1), 0, 2);
        break;
    case LayoutRow::Messages:
        set.showMessages = !set.showMessages;
        break;
    case LayoutRow::Crosshair:
        set.video_crosshair =
            (set.video_crosshair + (turn > 0 ? 1 : kCrosshairChoices - 1)) % kCrosshairChoices;
        break;
    case LayoutRow::CrosshairShape:
        set.video_crosshair_shape =
            (set.video_crosshair_shape + (turn > 0 ? 1 : kCrosshairShapes - 1)) % kCrosshairShapes;
        break;
    }
}

} // namespace engine
