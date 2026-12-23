// SPDX-License-Identifier: GPL-2.0-or-later
//
// A game's own demos: recorded in a game (OPTIONS: GAME: RECORD DEMO,
// g_demo), kept in its DEMOS folder (DEMOS/<game>/DEMOnnnn.LMP: its
// folder's name, DC_GameFolder), listed and played back from the launcher's
// GAME DETAILS: DEMOS. Plain Doom demos (1.9's format): shared as files.
//
#pragma once

#include <string>
#include <vector>

namespace engine {

struct DemoFile
{
    std::string path; // the file's, with its .LMP
    std::string name; // DEMO0001
    // From its header (0: not one this game wrote, 1.9's format).
    int skill = 0;   // 1-5
    int episode = 0; // 1-4 (DOOM II's: 1)
    int map = 0;
    int tics = 0; // how long it plays, a tic a 35th of a second
};

// The game's demos folder (with a '/'): its save id, else its title.
std::string DD_Folder(const std::string& game);
// Its demos, the newest (highest number) first.
std::vector<DemoFile> DD_List(const std::string& game);
// The next to record, made sure of its folder: the path without .LMP
// ("": none free).
std::string DD_NextPath(const std::string& game);

} // namespace engine
