// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_game_rows.h"

#include "game/m_settings.h"

namespace engine {

namespace {

enum class GameRow
{
    Messages,       // what you pick up, shown
    Crosshair,      // OFF, or its colour
    CrosshairShape, // its shape, while there is one
};

std::vector<GameRow> rowsNow()
{
    std::vector<GameRow> rows{GameRow::Messages, GameRow::Crosshair};
    if (M_Settings().video_crosshair > 0)
        rows.push_back(GameRow::CrosshairShape);
    return rows;
}

SettingRow describe(GameRow row)
{
    const Settings& set = M_Settings();
    switch (row) {
    case GameRow::Messages:
        return {"MESSAGES", set.showMessages ? "ON" : "OFF", "WHAT YOU PICK UP, AT THE TOP LEFT"};
    case GameRow::Crosshair:
        return {"CROSSHAIR", M_CrosshairName(set.video_crosshair),
                "A MARK WHERE YOU AIM: OFF, OR ITS COLOUR"};
    case GameRow::CrosshairShape:
        return {"SHAPE", M_CrosshairShapeName(set.video_crosshair_shape), "THE MARK'S", true};
    }
    return {};
}

} // namespace

std::vector<SettingRow> M_DescribeGameRows()
{
    std::vector<SettingRow> rows;
    for (const GameRow row : rowsNow())
        rows.push_back(describe(row));
    return rows;
}

void M_ChangeGameRow(int row, int turn)
{
    Settings& set = M_EditSettings();
    switch (rowsNow()[static_cast<std::size_t>(row)]) {
    case GameRow::Messages:
        set.showMessages = !set.showMessages;
        break;
    case GameRow::Crosshair:
        set.video_crosshair =
            (set.video_crosshair + (turn > 0 ? 1 : kCrosshairChoices - 1)) % kCrosshairChoices;
        break;
    case GameRow::CrosshairShape:
        set.video_crosshair_shape =
            (set.video_crosshair_shape + (turn > 0 ? 1 : kCrosshairShapes - 1)) % kCrosshairShapes;
        break;
    }
}

} // namespace engine
