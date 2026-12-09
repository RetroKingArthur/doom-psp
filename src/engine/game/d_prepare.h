// SPDX-License-Identifier: GPL-2.0-or-later
//
// Preparing a game's cache (the launcher's CACHE, CACHE ALL
// GAMES; -precache): the game started, its start's tables are kept as any
// start keeps them; then each of its levels is loaded once, its geometry
// built and kept (game/d_cache), with the progress on screen; then back to
// the launcher, which goes on to the next game if more are waiting.
#pragma once

namespace engine {

// After start-up (D_DoomMain, with -precache): never returns.
[[noreturn]] void D_PrepareCache();

} // namespace engine
