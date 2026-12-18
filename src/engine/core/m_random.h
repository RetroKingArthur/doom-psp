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


// Doom's "random" numbers: a walk through a fixed 256-entry table. Demo
// and network sync depend on the exact sequence, so the table and stepping
// must never change.
class RandomStream
{
public:
    int next()
    {
        index_ = (index_ + 1) & 0xff;
        return kTable[index_];
    }
    int index() const { return index_; }
    void reset() { index_ = 0; }

    // next() many times in a loop: the same numbers in the same order, the
    // place kept in a local until the run ends (stored back then).
    class Run
    {
    public:
        explicit Run(RandomStream& stream) : stream_(stream), index_(stream.index_) {}
        ~Run() { stream_.index_ = index_; }
        Run(const Run&) = delete;
        Run& operator=(const Run&) = delete;
        int next()
        {
            index_ = (index_ + 1) & 0xff;
            return kTable[index_];
        }

    private:
        RandomStream& stream_;
        int index_;
    };

private:
    static const unsigned char kTable[256];
    int index_ = 0;
};

// Two independent streams: the play simulation must only use P_Random so
// that cosmetic randomness (menus, screen wipes, sound pitch) cannot
// desynchronise demos and network games.
// Used only through the functions below.
namespace random_internal {
extern RandomStream g_playsim;
extern RandomStream g_misc;
} // namespace random_internal

// Returns a number from 0 to 255 for anything outside the play simulation.
inline int M_Random()
{
    return random_internal::g_misc.next();
}

// A run of M_Random()s in a loop (RandomStream::Run).
inline RandomStream& M_RandomStream()
{
    return random_internal::g_misc;
}

// As M_Random, but used only by the play simulation.
inline int P_Random()
{
    return random_internal::g_playsim.next();
}

// Fix randoms for demos.
inline void M_ClearRandom()
{
    random_internal::g_misc.reset();
    random_internal::g_playsim.reset();
}

// Where each stream is (network consistency checks, sync logs).
inline int M_RandomIndex()
{
    return random_internal::g_misc.index();
}

inline int P_RandomIndex()
{
    return random_internal::g_playsim.index();
}

} // namespace engine
