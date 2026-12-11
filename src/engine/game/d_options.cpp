// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_options.h"
#include "core/per_game.h"

namespace engine::options_internal {

GameOptions g_options;

// A game's, gone with it (core/per_game.h).
PER_GAME(options_internal::g_options);

} // namespace engine::options_internal
