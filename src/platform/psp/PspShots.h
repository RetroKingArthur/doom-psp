// SPDX-License-Identifier: GPL-2.0-or-later
//
// Screenshots: the sound button (the note, ♪), tapped, takes one; held, the
// system mutes as it always does. What is on the display is copied by the
// GE as a frame is shown (no time of the game's), and saved as a PNG in the
// PSP's PICTURE folder (Photo, DOOM) by a thread below the game's.
//
// The button is the system's: only kernel mode sees it. A callback of the
// controller driver is set once, through the custom firmware's kernel
// bridge (KernelCall.c); without it there is no button, nothing else.
//
#pragma once

#include <cstdint>
#include <string>

namespace psp::shots {

// The button watched (at start), and no longer (before the program ends).
void watch();
void unwatch();
bool watched();

// Whether the button was tapped since the last call (pressed and let go
// sooner than a mute's hold).
bool tapped();

// One asked for: the next frame shown is taken. false: one is still being
// saved, or there is no room for it (said by news()).
bool request();
// One wanted, not taken yet (the frames drawn now are the ones it is of).
bool wanted();
// Where they go: PICTURE/DOOM/ on the device the game runs from.
std::string folder();
// The game the next ones are of (platform::kShotsIndex's).
void setTag(const std::string& tag);
// For the frame being made: the memory the GE copies the display into
// (480 x 272, 32 bits a pixel, `kStride` pixels a row), if one is wanted.
std::uint32_t* target();
constexpr int kWidth = 480, kHeight = 272, kStride = 512;
// The GE has copied it: saved, meanwhile.
void captured();
// Each frame (the game's thread): while a shot is saved, a few milliseconds
// given to its thread, which runs below the game's (a busy view left it
// none: 30 seconds of the Memory Stick written a little at a time).
void giveTime();

// What came of the last one, once: "SCREENSHOT SAVED: DOOM0003", or why
// not; "" nothing new.
std::string news();

} // namespace psp::shots
