// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_settings.h"
#include "core/per_game.h"

namespace engine::settings_internal {

Settings g_settings;

// A game's, gone with it (core/per_game.h).
PER_GAME(settings_internal::g_settings);

} // namespace engine::settings_internal
