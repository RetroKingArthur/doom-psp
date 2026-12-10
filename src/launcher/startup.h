// SPDX-License-Identifier: GPL-2.0-or-later
//
// The start-up, the launcher's: everything before the game, so it starts
// from a state known to be valid.
//   1. the installation: installs, or moves an older install's files; else
//      nothing (src/install);
//   2. the arguments read (arguments.h) and checked (src/validation);
//   3. the settings loaded, completed (the installation) and checked (the
//      validation);
//   4. the launcher's screens (launcher.h): what to play, unless -iwad
//      says (tests, the host build).
// The engine (D_DoomMain) begins with it and plays what it chose.
//
#pragma once

#include <string>
#include <vector>

namespace engine {

// What the start-up chose: the add-on files and where a new game starts
// (none chosen, -iwad: none, the first map).
struct Launch
{
    std::vector<std::string> files;
    std::vector<std::string> deh;
    int firstMap = 1;
};

Launch L_StartUp();

} // namespace engine
