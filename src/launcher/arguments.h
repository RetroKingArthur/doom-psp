// SPDX-License-Identifier: GPL-2.0-or-later
//
// The arguments, for the start-up (startup.h): the command line's (none on
// the PSP), "@file"s', then doomargs.txt's, each checked (validation) before
// any is used; then the launcher's own (a network game's). myargv holds them.
//
// doomargs.txt is this file's: where it is, its format (words separated by
// spaces or new lines; "#" begins a comment, to the end of its line), how it
// is first written (from the validation's options) and how an older one is
// completed. The installation only asks for it to be written when missing.
//
#pragma once

#include <string>
#include <vector>

namespace engine {

// doomargs.txt: beside the program (the PSP: the EBOOT's folder).
std::string L_ArgsFile();
// doomargs.txt as first written: every option (the validation's), each with
// what it does; all but the master server switched off (#).
std::string L_ArgsTemplate();
// An older doomargs.txt without any -masterserver line: given one, switched
// on; true if it was (one switched off, behind a #, stays off).
bool L_AddMasterServer();

// Reads and checks the arguments, and makes them myargv.
void L_ReadArguments();
// Arguments added after start-up's own (the launcher's network game).
void L_AddArguments(const std::vector<std::string>& args);

} // namespace engine
