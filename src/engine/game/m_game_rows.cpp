// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_game_rows.h"

#include "game/m_settings.h"

namespace engine {

std::vector<SettingRow> M_DescribeGameRows()
{
    return {{"MESSAGES", M_Settings().showMessages ? "ON" : "OFF",
             "WHAT YOU PICK UP, AT THE TOP LEFT"}};
}

void M_ChangeGameRow(int row, int /*turn*/)
{
    if (row == kMessagesRow)
        M_EditSettings().showMessages = !M_Settings().showMessages;
}

} // namespace engine
