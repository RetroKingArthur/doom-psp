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
//  The playsim's interface to the rest of the engine: spawning and
//  removing map objects, walking the thinker list, the player's tic and
//  the few constants and tables the HUD, automap and game loop read.
//  The playsim's own files share play/p_local.h.
//
//-----------------------------------------------------------------------------

#pragma once

#include <type_traits>

#include "core/d_items.h"
#include "core/d_think.h"
#include "core/doomdef.h"
#include "core/info.h"
#include "core/m_fixed.h"
#include "play/p_level.h"
#include "play/p_mobj.h"

namespace engine {

struct player_t;

constexpr auto MAXHEALTH = 100;

// mapblocks are used to check movement
// against lines and things
constexpr auto MAPBLOCKUNITS = 128;

// player radius for movement checking
constexpr auto PLAYERRADIUS = 16 * FRACUNIT;

extern const int* const maxammo; // NUMAMMO entries

mobj_t* P_SpawnMobj(fixed_t x, fixed_t y, fixed_t z, mobjtype_t type);
void P_RemoveMobj(mobj_t* th);
boolean P_CheckPosition(mobj_t* thing, fixed_t x, fixed_t y);
void P_PlayerThink(player_t* player);
// The player's view height and bob, from where it stands (p_user).
void P_CalcHeight(player_t* player);

// Both the head and tail of the thinker list. Only p_tick (which links and
// unlinks thinkers) and p_saveg (which frees them all on load) use it by
// name; everything else walks the list with P_Thinkers() and P_Mobjs().
namespace thinker_internal {
extern thinker_t g_thinkercap;
} // namespace thinker_internal

//
// Range-for over the thinker list:
//   for (thinker_t* th : P_Thinkers())   every thinker
//   for (mobj_t* mo : P_Mobjs())         live map objects only
// Bodies may mark thinkers removed (that is deferred) but must not unlink.
//
template <bool MobjsOnly>
class ThinkerIterator
{
public:
    using value_type = std::conditional_t<MobjsOnly, mobj_t*, thinker_t*>;

    explicit ThinkerIterator(thinker_t* th) : th_(th) { skip(); }
    value_type operator*() const { return reinterpret_cast<value_type>(th_); }
    ThinkerIterator& operator++()
    {
        th_ = th_->next;
        skip();
        return *this;
    }
    bool operator!=(const ThinkerIterator& other) const { return th_ != other.th_; }

private:
    void skip()
    {
        if constexpr (MobjsOnly)
            while (th_ != &thinker_internal::g_thinkercap && !th_->thinksAs<mobj_t>())
                th_ = th_->next;
    }
    thinker_t* th_;
};

template <bool MobjsOnly>
struct ThinkerRange
{
    ThinkerIterator<MobjsOnly> begin() const
    {
        return ThinkerIterator<MobjsOnly>(thinker_internal::g_thinkercap.next);
    }
    ThinkerIterator<MobjsOnly> end() const
    {
        return ThinkerIterator<MobjsOnly>(&thinker_internal::g_thinkercap);
    }
};

inline ThinkerRange<false> P_Thinkers()
{
    return {};
}
inline ThinkerRange<true> P_Mobjs()
{
    return {};
}

} // namespace engine
