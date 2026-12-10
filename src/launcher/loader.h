// SPDX-License-Identifier: GPL-2.0-or-later
//
// From the program's start to the launcher's first frame: a black screen,
// the loading wheel (I_Busy) turning on it at once, LOADING under it, the
// same wheel every load shows. No game is loaded yet: its colours come from
// a palette made here.
//
// Not shown when the launcher is not (-iwad).
//
#pragma once

namespace engine::launcher {

class Loader
{
public:
    // The screen black, the wheel turning (the first time; then nothing).
    void begin();
    // The wheel a step on, if it is time (cheap).
    void tick();
    // The wheel stopped (the launcher's first frame next, or a game handed
    // over). Again, or never begun: nothing.
    void finish();

private:
    bool begun_ = false;
    bool finished_ = false;
};

// The launcher's one loader.
Loader& L_Loader();

} // namespace engine::launcher
