// SPDX-License-Identifier: GPL-2.0-or-later
//
// The settings page in the game's menu (m_menu): over the dimmed game, laid
// out as the launcher's screens are, a row of tabs (L and R) at the top, the
// tab's settings under it and the buttons at the bottom. SOUND is the
// launcher's; the other tabs are placeholders so far.
//
#pragma once

namespace engine {

// Opened: at its first tab.
void M_OpenSettingsPage();
// A menu's key (but back and close, m_menu's): L and R the tab, up and down
// the row, left, right and confirm its value.
void M_SettingsPageKey(int key);
// The row chosen, or the tab's title if it has none (scripted tests).
const char* M_SettingsPageItem();
// `melting`: in a screen wipe (R_DimFrame).
void M_DrawSettingsPage(bool melting);

} // namespace engine
