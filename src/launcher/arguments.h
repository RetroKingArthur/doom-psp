// SPDX-License-Identifier: GPL-2.0-or-later
//
// The arguments, for the start-up (startup.h): the command line's (none on
// the PSP), "@file"s', then doomargs.txt's, each checked (validation) before
// any is used; then the launcher's own (a network game's). myargv holds them.
//
#pragma once

#include <string>
#include <vector>

namespace engine {

// Reads and checks the arguments, and makes them myargv.
void L_ReadArguments();
// Arguments added after start-up's own (the launcher's network game).
void L_AddArguments(const std::vector<std::string>& args);

} // namespace engine
