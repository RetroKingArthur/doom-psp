// SPDX-License-Identifier: GPL-2.0-or-later
//
// Simulation/render sync log: the regression oracle for refactoring.
//
//   -synclog <name>   writes <savedir>/<name>.sync with one line per game tic
//                     ("T <tic> <hash>") hashing the RNG state and every
//                     map object, plus a line per displayed frame
//                     ("F <tic> <hash>") hashing the framebuffer.
//
//   -dumpframe <tic>  writes <savedir>/frame<tic>.pcx of the frame drawn at
//                     that tic, for finding where two runs differ.
//
// Played back from a recorded demo with -timedemo, two builds that produce
// identical logs have identical game logic and identical rendering. Frame
// hashes are of the software renderer's frame, so a logging run always
// renders in software.
//
#pragma once

namespace engine {


void SL_Init();
void SL_Tick();  // end of G_Ticker
void SL_Frame(); // after D_Display

// True when frames are hashed (or dumped): the view must be software-drawn.
bool SL_NeedsSoftwareFrames();

} // namespace engine
