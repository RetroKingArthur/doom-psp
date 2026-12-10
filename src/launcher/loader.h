// SPDX-License-Identifier: GPL-2.0-or-later
//
// The loading screen, from the settings loaded to the launcher's first
// frame: what is happening (FINDING YOUR GAMES, READING SONGS AND FONTS...)
// and how far along (a count, a bar). In a Doom game's look (its title
// picture, palette and font: the game last played, else the first found)
// as soon as there is one; before, and with none, in its own font and
// colours.
//
// Not shown when the launcher is not (-iwad). -loadershot N: the emulator's
// display captured at its Nth frame (a screenshot of it, for tests).
//
#pragma once

#include <cstdint>
#include <string>

namespace engine::launcher {

struct Look;

class Loader
{
public:
    // What is happening; done of total (0 total: no count, the bar moves).
    // Redrawn when the words change, else at most every 50 ms.
    void show(const std::string& what, int done = 0, int total = 0);
    // From now on in that game's look (its IWAD), unless it has none to
    // give (no palette); the first one given stays.
    void useGame(const std::string& iwad);

private:
    void draw(const std::string& what, int done, int total);

    void start();

    bool started_ = false;
    const Look* look_ = nullptr; // the game's (null: its own)
    std::string shown_;
    std::uint64_t drawnAt_ = 0;
    int frames_ = 0;
};

// The launcher's one loading screen.
Loader& L_Loader();

} // namespace engine::launcher
