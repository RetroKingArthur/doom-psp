// SPDX-License-Identifier: GPL-2.0-or-later
//
// The loading screen, from the settings loaded to the launcher's first
// frame: what is happening (FINDING YOUR GAMES, READING SONGS AND FONTS...)
// and how far along, 0 to 100 (each step its stretch of the bar), under
// DOOM PSP EDITION. All of it made here (its letters, colours, the stone
// and the fire below): nothing of a game is read for it.
//
// Not shown when the launcher is not (-iwad). -loadershot N: the emulator's
// display captured at its Nth frame (a screenshot of it, for tests).
//
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace engine::launcher {

class Loader
{
public:
    // The steps, in order: each has its words and its stretch of the bar.
    enum class Stage
    {
        FindingGames,      // 0-45%: the WADs found and read (the catalogue)
        PreparingLauncher, // 45-55%
        StartingSound,     // 55-60%
        ReadingSongs,      // 60-100%: the WADs scanned for songs and fonts
        Ready,             // 100%
    };
    // The step and how far into it (done of total; 0 total: its start).
    // Redrawn as the percentage moves, else at most every 33 ms (the fire
    // burns on with each).
    void show(Stage stage, int done = 0, int total = 0);
    // Between show's: the same step, the fire burning on (at most every 33
    // ms), while a long read waits. Nothing before the first show or after
    // Ready.
    void keepMoving();

private:
    void start();
    void draw(const char* what, int percent);
    void burn(); // the fire, a step on

    bool started_ = false;
    bool finished_ = false;
    const char* words_ = ""; // the step shown
    int percent_ = -1;
    std::uint64_t drawnAt_ = 0;
    int frames_ = 0;
    std::vector<std::uint8_t> fire_; // its heat, kFireWidth x kFireHeight
    std::uint32_t seed_ = 0x2545f491u;
};

// The launcher's one loading screen.
Loader& L_Loader();

} // namespace engine::launcher
