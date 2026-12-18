// SPDX-License-Identifier: GPL-2.0-or-later
//
// The settings page in the game's menu (m_menu): over the dimmed game, laid
// out as the launcher's screens are, a row of tabs (L and R) at the top, the
// tab's settings under it and the buttons at the bottom. They are the
// launcher's SETTINGS' too, their rows made and drawn once (ui/m_*_rows,
// ui/v_rows). KEY BINDINGS, in CONTROLS, opens its own list.
//
#pragma once

namespace engine {

// Opened: at its first tab.
void M_OpenSettingsPage();
// A menu's key (but START's): L and R the tab, up and down the row, left,
// right and confirm its value; Triangle hides the page, to see the game
// behind, and any brings it back. False: back, for m_menu to do.
bool M_SettingsPageKey(int key);
// The page closed (back to the menu, or the menus closed): what was changed
// saved (default.cfg) at once, not only as the game ends (the HOME button,
// a flat battery: never).
void M_SettingsPageClosed();
bool M_SettingsPageHidden();
// The row chosen, or HIDDEN (scripted tests).
const char* M_SettingsPageItem();
// `melting`: in a screen wipe (R_DimFrame).
void M_DrawSettingsPage(bool melting);

} // namespace engine
