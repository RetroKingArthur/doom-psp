// SPDX-License-Identifier: GPL-2.0-or-later
//
// One game, from its start until it is left. Who starts it, and what comes
// after, is not the engine's: see program/.
//
#pragma once

#include <string>
#include <vector>

namespace engine {

// What to play: the game and its mod (D_SetLaunch has told which), the
// files to load with it and where a new game starts. Empty (-iwad: tests,
// the host build): the arguments say.
struct Launch
{
    std::vector<std::string> files;
    std::vector<std::string> deh;
    int firstMap = 1;
    // Gameplay mods on top (game/d_mods), in order: each one's WADs and
    // patches, loaded after the game's own.
    struct Mod
    {
        std::vector<std::string> files;
        std::vector<std::string> deh;
    };
    std::vector<Mod> mods;
};

// Plays it. Returns once the game is left, with nothing of it kept: its
// variables are as the program started them (core/per_game), its memory
// and files let go.
void D_PlayGame(const Launch& launch);

// Leaves the game, from wherever it is being played, seeing to what a
// player expects first: the picture melts away, the others of a network
// game are told, the settings are saved. Never returns: the calls down to
// here are unwound (what they hold is let go), and D_PlayGame ends.
[[noreturn]] void D_LeaveGame();
// The zone has no room for `bytes` (all it could purge purged): in a game
// being played, the player told (a map too big for this PSP's memory) and
// the game left (D_LeaveGame), back to the launcher. Returns only outside a
// game (the caller's error then ends the program).
void D_OutOfMemory(int bytes);

} // namespace engine
