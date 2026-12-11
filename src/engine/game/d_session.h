// SPDX-License-Identifier: GPL-2.0-or-later
//
// The program's games, one after another: the launcher, a game, the
// launcher again, without the program starting over.
//
#pragma once

namespace engine {

// Leaves the game, from wherever it is being played: back to the launcher.
// What the player is to keep (the settings, the others of a network game
// told) is seen to first by the caller. Never returns: the calls down to
// here are unwound (what they hold is let go), then the game is unloaded
// (core/per_game) and the program's start-up runs again.
[[noreturn]] void D_ToLauncher();

// Plays until the player closes the program. `nextArguments` (tests): the
// arguments of the next game, false for no more; none: the same again.
using NextArguments = bool (*)(int& argc, char**& argv);
[[noreturn]] void D_PlayGames(int argc, char** argv, NextArguments nextArguments);

} // namespace engine
