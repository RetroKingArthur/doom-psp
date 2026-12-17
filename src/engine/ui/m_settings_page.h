// SPDX-License-Identifier: GPL-2.0-or-later
//
// The settings page in the game's menu (m_menu): over the dimmed game, laid
// out as the launcher's screens are, a row of tabs (L and R) at the top and
// the buttons at the bottom. The tabs are placeholders so far, with nothing
// under them.
//
#pragma once

namespace engine {

// Opened: at its first tab.
void M_OpenSettingsPage();
// The tab before (-1) or after (+1), round.
void M_SwitchSettingsTab(int direction);
// The current tab's title (scripted tests).
const char* M_SettingsTabTitle();
// `melting`: in a screen wipe (R_DimFrame).
void M_DrawSettingsPage(bool melting);

} // namespace engine
