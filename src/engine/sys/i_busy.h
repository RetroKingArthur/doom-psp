// SPDX-License-Identifier: GPL-2.0-or-later
//
// Something slow under way (the program starting, a game, a level
// loading): a wheel of embers turning in the middle of the screen, LOADING
// under it, over the last frame shown (darkened round it, blending in), so
// the game is not taken for hung. Shown only once the work has taken a
// third of a second (a quick load shows nothing), or at once.
//
// Where the platform has an animation thread (System::startAnimation) the
// wheel turns on it, 30 frames a second, whatever the work is doing; else
// I_BusyTick draws it, 15 a second, when the work calls it.
//
// I_BusyBegin and I_BusyEnd around the work; I_BusyTick often within it
// (cheap: a look at the clock, mostly). Nested Begin/End pairs count as one.
//
#pragma once

#include <cstdint>

namespace engine {

enum class BusyLook
{
    Delayed, // after a third of a second (at once right after another load)
    AtOnce,
    // At once, the frame shown melting away first as Doom's screen wipe
    // does (a game started from the launcher); I_BusyEnd waits for the melt
    // to end. (A frame of one colour: nothing to melt.)
    Melt,
    // The same melt onto plain black, no wheel: the game is being left
    // (QUIT GAME), the launcher's own wheel next.
    MeltAway,
};
void I_BusyBegin(BusyLook look = BusyLook::Delayed);
void I_BusyTick();
void I_BusyEnd();
// Whether something slow is under way (between Begin and End).
bool I_BusyActive();
// The work under way is making the cache (what it keeps was not there: a
// game's first start, a level's first load): PREPARING THE CACHE, ONLY THE
// FIRST TIME under the wheel instead of LOADING, till the work ends (the
// next starts as LOADING again). Called from the cache (DC: a miss).
void I_BusyPreparing();
// A melt (BusyLook::Melt) seen through. Drawn by ticks: nothing.
void I_BusyWaitMelt();
// The game is being left, whatever was under way: a melt seen through, then
// nothing drawn any more (the last picture stays).
void I_BusyStop();

} // namespace engine
