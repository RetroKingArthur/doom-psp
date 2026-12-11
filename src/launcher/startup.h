// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's turn: before the first game and after each, everything up
// to a game, so it starts from a state known to be valid.
//   1. the arguments read (arguments.h) and checked (validation/);
//   2. the settings loaded, completed (the installation) and checked (the
//      validation);
//   3. its screens (launcher.h): what to play, unless -iwad says (tests,
//      the host build).
// It leaves nothing in memory but the arguments and settings the game goes
// by. Who calls it, and plays what it chose: program/.
//
#pragma once

#include "game/d_session.h"

namespace engine {

class Installation;

// `installation`: the program's, its files checked already.
Launch L_Choose(Installation& installation);

} // namespace engine
