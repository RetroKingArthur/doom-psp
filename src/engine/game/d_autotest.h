// SPDX-License-Identifier: GPL-2.0-or-later
//
// Scripted test driver.
//
// Enabled with "-autotest <script>" (path relative to the data directory).
// The script is a list of "<frame> <command> [args]" lines, where frame
// counts iterations of the main loop:
//
//     # comments and blank lines are ignored
//     40   hold  start          # buttons held from this frame on
//     44   release              # release all buttons
//     46   tap   cross          # pressed for one poll of the pad only
//     60   stick 0 -1           # analog stick position (-1..1)
//     120  shot  title          # writes <savedir>/title.pcx (once a game is loaded)
//     130  display              # emulator captures the display (GPU output)
//     200  exit                 # leaves the level (also: secretexit)
//     210  specials             # sets off every special line but exits
//     220  census               # prints monsters alive, dead and friendly
//     230  text  192.168.1.20   # what the on-screen keyboard "types" next
//     1    waitlevel            # frames stop counting until a level runs
//     1    waitplayers 3        # ...until the network game's waiting room
//                                 # has that many players
//     2    countics             # from here frames are game tics
//     1    once                 # back in the launcher, the script's run ends
//     1    times 6              # ...only after so many games
//     20   turns down up        # this game's button held: each in turn
//     260  launcher             # QUIT GAME: back to the launcher
//     280  sleep 1500           # as if the console slept 1.5 s
//     300  expect item M_SAVEG       # also: expect menu, nomenu, level,
//                                    # paused, unpaused, notics, tics (none run
//                                    # since the last sleep, or some),
//                                    # launched <TITLE> (the launcher's choice)
//     500  quit
//
// Button names: up down left right cross circle square triangle l r start
// select. Scripted input replaces the real pad while the script runs, so
// the same script produces the same run on hardware and in an emulator.
//
#pragma once

namespace engine {


void AT_Init();  // after the platform is installed, before input is used
void AT_Frame(); // once per main-loop iteration, after drawing
// A script's "sleep": as platform::System::sleepComing.
bool AT_SleepComing();

} // namespace engine
