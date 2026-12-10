// SPDX-License-Identifier: GPL-2.0-or-later
//
// The loading screen, from the settings loaded to the launcher's first
// frame: what is happening (FINDING YOUR GAMES, READING SONGS AND FONTS...)
// and how far along (a count, a bar). Nothing of a game is loaded yet, so it
// draws with its own font and colours.
//
// Not shown when the launcher is not (-iwad). -loadershot N: the emulator's
// display captured at its Nth frame (a screenshot of it, for tests).
//
#pragma once

#include <cstdint>
#include <string>

namespace engine::launcher {

class Loader
{
public:
    // What is happening; done of total (0 total: no count, the bar moves).
    // Redrawn when the words change, else at most every 50 ms.
    void show(const std::string& what, int done = 0, int total = 0);

private:
    void draw(const std::string& what, int done, int total);

    bool started_ = false;
    std::string shown_;
    std::uint64_t drawnAt_ = 0;
    int frames_ = 0;
};

// The launcher's one loading screen.
Loader& L_Loader();

} // namespace engine::launcher
