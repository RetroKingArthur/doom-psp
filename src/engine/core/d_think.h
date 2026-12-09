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
//  MapObj data. Map Objects or mobjs are actors, entities,
//  thinker, take-your-pick... anything that moves, acts, or
//  suffers state changes of more or less violent nature.
//
//-----------------------------------------------------------------------------


#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace engine {


struct mobj_t;
struct player_t;
struct pspdef_t;

// State action. The state table (info.cpp) mixes two kinds of action:
// actor actions taking an mobj and weapon actions taking (player, psprite).
// The caller always knows which one it is dealing with (P_SetMobjState vs
// P_SetPsprite) and calls that member; constexpr converting constructors
// let the whole state table be built at compile time without casts.
struct actionf_t
{
    void (*mobj)(mobj_t*) = nullptr;
    void (*psp)(player_t*, pspdef_t*) = nullptr;

    constexpr actionf_t() = default;
    constexpr actionf_t(std::nullptr_t) {}
    constexpr actionf_t(void (*f)(mobj_t*)) : mobj(f) {}
    constexpr actionf_t(void (*f)(player_t*, pspdef_t*)) : psp(f) {}
};

// What a thinker is: each kind heads one struct and has one think function
// (P_RunThinkers dispatches on it). The struct declares its kind as
// kThinkerKind.
enum class ThinkerKind : std::uint8_t
{
    None, // not set up yet: does not think
    Mobj,
    Ceiling,
    Door,
    Floor,
    Plat,
    LightFlash,
    Strobe,
    Glow,
    FireFlicker,
    Elevator, // Boom's
    Scroll,
    Pusher,
};

// Doubly linked list of actors. A thinker's memory is not cleared when it
// is allocated: start() sets all its state.
struct thinker_t
{
    struct thinker_t* prev;
    struct thinker_t* next;
    ThinkerKind kind;
    bool stopped; // in stasis: stays linked (and saved) but does not think
    bool removed; // removal is deferred: P_RemoveThinker marks, P_RunThinkers unlinks

    // Makes this thinker, the head of a T, think as a T (as setting its
    // think function did, this also brings a removed one back).
    template <typename T>
    void start()
    {
        kind = T::kThinkerKind;
        stopped = false;
        removed = false;
    }

    // Whether this is a T that is thinking (not in stasis, not removed).
    template <typename T>
    bool thinksAs() const
    {
        return kind == T::kThinkerKind && !stopped && !removed;
    }

    void stopThinking() { stopped = true; }
    bool isStopped() const { return !removed && (kind == ThinkerKind::None || stopped); }

    void markRemoved() { removed = true; }
    bool isRemoved() const { return removed; }
};

static_assert(std::is_trivially_copyable_v<thinker_t>, "thinkers live in zone memory");

} // namespace engine
