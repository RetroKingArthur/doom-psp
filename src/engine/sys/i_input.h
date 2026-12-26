// SPDX-License-Identifier: GPL-2.0-or-later
//
// Gamepad -> Doom event translation.
//
// The platform reports abstract pad state; this module turns it into the
// key/joystick events the engine's responders understand. It is
// context-aware: in menus the pad navigates (arrows, Enter, Backspace with
// auto-repeat); in game each button sends its bound key (pad_* config
// entries) and the analog stick produces proportional movement.
//
#pragma once

#include "platform/Platform.h"

namespace engine {


// Starts applying the controls' settings (DEAD ZONE), now and as they change;
// again once a game's settings are read.
void I_InitInput();
void I_PollInput();

// Native text entry (PSP: on-screen keyboard). `buffer` holds the initial
// text and receives the result. Returns false when cancelled.
bool I_EditText(const char* title, char* buffer, int maxLength);

// Key bound to each pad button while playing, indexed by bit position of
// platform::PadButton. Persisted as pad_up, pad_down, ... in the config.

// Analog stick tuning (persisted).

} // namespace engine
