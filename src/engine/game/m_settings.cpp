// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_settings.h"
#include "core/per_game.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace engine::settings_internal {

Settings g_settings;

// A game's, gone with it (core/per_game.h).
PER_GAME(settings_internal::g_settings);

} // namespace engine::settings_internal

namespace engine {

namespace {
// (Not a game's: those listening stay from one game to the next.)
std::vector<std::pair<SettingGroup, void (*)()>> g_listeners;
} // namespace

void M_ListenSettings(SettingGroup group, void (*apply)())
{
    const std::pair<SettingGroup, void (*)()> listener{group, apply};
    if (std::find(g_listeners.begin(), g_listeners.end(), listener) == g_listeners.end())
        g_listeners.push_back(listener);
}

void M_SettingsChanged(SettingGroup group)
{
    for (const auto& [listened, apply] : g_listeners)
        if (listened == group)
            apply();
}

} // namespace engine
