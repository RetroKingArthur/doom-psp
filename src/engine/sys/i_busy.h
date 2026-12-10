// SPDX-License-Identifier: GPL-2.0-or-later
//
// Something slow under way (a level loading, the game's start): a wheel of
// embers turning in the middle of the screen, over the last frame shown
// (darkened round it, blending in), so the game is not taken for hung.
// Shown only once the work has taken a third of a second (a quick load
// shows nothing), turned every 66 ms while it goes on.
//
// I_BusyBegin and I_BusyEnd around the work; I_BusyTick often within it
// (cheap: a look at the clock, mostly). Nested Begin/End pairs count as one.
//
#pragma once

#include <cstdint>

namespace engine {

void I_BusyBegin();
void I_BusyTick();
void I_BusyEnd();

// The colours the wheel picks its own from while no game is loaded (no
// PLAYPAL yet: the launcher's loading screen's), 256 RGB triples; kept.
void I_BusyPalette(const std::uint8_t* rgb);

} // namespace engine
