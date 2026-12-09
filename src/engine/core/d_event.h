// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
// DESCRIPTION:
//
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/doomtype.h"

namespace engine {


//
// Event handling.
//

// Input event types.
enum evtype_t
{
    ev_keydown,
    ev_keyup,
    ev_mouse,
    ev_joystick
};

// Event structure.
struct event_t
{
    evtype_t type;
    int data1; // keys / mouse/joystick buttons
    int data2; // mouse/joystick x move
    int data3; // mouse/joystick y move
};


enum gameaction_t
{
    ga_nothing,
    ga_loadlevel,
    ga_newgame,
    ga_loadgame,
    ga_savegame,
    ga_playdemo,
    ga_completed,
    ga_victory,
    ga_worlddone,
    ga_screenshot
};


//
// Button/action code definitions.
//
enum buttoncode_t
{
    // Press "Fire".
    BT_ATTACK = 1,
    // Use button, to open doors, activate switches.
    BT_USE = 2,

    // Flag: game events, not really buttons.
    BT_SPECIAL = 128,
    BT_SPECIALMASK = 3,

    // Flag, weapon change pending.
    // If true, the next 3 bits hold weapon num.
    BT_CHANGE = 4,
    // The 3bit weapon mask and shift, convenience.
    BT_WEAPONMASK = (8 + 16 + 32),
    BT_WEAPONSHIFT = 3,

    // Pause the game.
    BTS_PAUSE = 1,
    // Save the game at each console.
    BTS_SAVEGAME = 2,

    // Savegame slot numbers
    //  occupy the second byte of buttons.
    BTS_SAVEMASK = (4 + 8 + 16),
    BTS_SAVESHIFT = 2,
};


//
// GLOBAL VARIABLES
//
// Fixed-capacity FIFO of input events between the platform input code and
// the responder chain. When full, new events are dropped (the original ring
// buffer silently overwrote itself and lost the whole queue).
class EventQueue
{
public:
    static constexpr int kCapacity = 64;

    void push(const event_t& ev)
    {
        const int next = (head_ + 1) % kCapacity;
        if (next == tail_)
            return;
        events_[head_] = ev;
        head_ = next;
    }

    bool pop(event_t& ev)
    {
        if (tail_ == head_)
            return false;
        ev = events_[tail_];
        tail_ = (tail_ + 1) % kCapacity;
        return true;
    }

private:
    event_t events_[kCapacity]{};
    int head_ = 0;
    int tail_ = 0;
};


} // namespace engine
