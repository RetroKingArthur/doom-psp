// SPDX-License-Identifier: GPL-2.0-or-later
//
// The program: the launcher and its games in turn, until the player closes
// it. It alone knows both; the launcher says what to play (launcher/startup)
// and the engine plays it (engine/game/d_session), neither knowing what
// comes before or after.
//
// Called by the platform's main(), once its services are installed
// (platform::install).
//
#pragma once

namespace program {

// The arguments of the next game, false for no more (tests: several games
// in a run, each with its own). None: the same again, for ever.
using NextArguments = bool (*)(int& argc, char**& argv);

// Never returns: the program ends from within (the HOME button, an error).
[[noreturn]] void run(int argc, char** argv, NextArguments next = nullptr);

} // namespace program
