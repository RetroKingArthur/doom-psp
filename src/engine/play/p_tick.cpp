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
// $Log:$
//
// DESCRIPTION:
//	Archiving: SaveGame I/O.
//	Thinker, Ticker.
//
//-----------------------------------------------------------------------------

#include "core/z_zone.h"
#include "core/per_game.h"
#include "game/g_demo.h"
#include "play/p_local.h"
#include "play/p_scroll.h"

#include "core/doomstat.h"
#include "game/g_session.h"
#include "ui/m_menu.h"

#include "game/d_perf.h"
#include "platform/Platform.h"

namespace engine {


//
// THINKERS
// All thinkers should be allocated by Z_Malloc
// so they can be operated on uniformly.
// The actual structures will vary in size,
// but the first element must be thinker_t.
//


// Both the head and tail of the thinker list.
namespace thinker_internal {
thinker_t g_thinkercap;
} // namespace thinker_internal

using thinker_internal::g_thinkercap;


//
// P_InitThinkers
//
// Counts changes to the things there are and what they are (one added,
// removed or freed, one's side or kind changed): what is worked out from
// them all can be kept until the count moves (P_ThingsGeneration).
static unsigned g_thingsGeneration = 1;

void P_ThingsChanged()
{
    ++g_thingsGeneration;
}

unsigned P_ThingsGeneration()
{
    return g_thingsGeneration;
}

void P_InitThinkers()
{
    g_thinkercap.prev = g_thinkercap.next = &g_thinkercap;
    P_ThingsChanged();
}


//
// P_AddThinker
// Adds a new thinker at the end of the list.
//
void P_AddThinker(thinker_t* thinker)
{
    g_thinkercap.prev->next = thinker;
    thinker->next = &g_thinkercap;
    thinker->prev = g_thinkercap.prev;
    g_thinkercap.prev = thinker;
    P_ThingsChanged();
}


//
// P_RemoveThinker
// Deallocation is lazy -- it will not actually be freed
// until its thinking turn comes up.
//
void P_RemoveThinker(thinker_t* thinker)
{
    // FIXME: NOP.
    thinker->markRemoved();
    P_ThingsChanged();
}

// Runs one thinker's think function, by its kind.
static void P_Think(thinker_t* th)
{
    // Each kind of thinker heads its struct (standard layout).
    switch (th->kind) {
    case ThinkerKind::None:
        break;
    case ThinkerKind::Mobj:
        P_MobjThinker(reinterpret_cast<mobj_t*>(th));
        break;
    case ThinkerKind::Ceiling:
        T_MoveCeiling(reinterpret_cast<ceiling_t*>(th));
        break;
    case ThinkerKind::Door:
        T_VerticalDoor(reinterpret_cast<vldoor_t*>(th));
        break;
    case ThinkerKind::Floor:
        T_MoveFloor(reinterpret_cast<floormove_t*>(th));
        break;
    case ThinkerKind::Plat:
        T_PlatRaise(reinterpret_cast<plat_t*>(th));
        break;
    case ThinkerKind::LightFlash:
        T_LightFlash(reinterpret_cast<lightflash_t*>(th));
        break;
    case ThinkerKind::Strobe:
        T_StrobeFlash(reinterpret_cast<strobe_t*>(th));
        break;
    case ThinkerKind::Glow:
        T_Glow(reinterpret_cast<glow_t*>(th));
        break;
    case ThinkerKind::FireFlicker:
        T_FireFlicker(reinterpret_cast<fireflicker_t*>(th));
        break;
    case ThinkerKind::Elevator:
        T_MoveElevator(reinterpret_cast<elevator_t*>(th));
        break;
    case ThinkerKind::Scroll:
        T_Scroll(reinterpret_cast<scroll_t*>(th));
        break;
    case ThinkerKind::Pusher:
        T_Pusher(reinterpret_cast<pusher_t*>(th));
        break;
    }
}

//
// P_RunThinkers
//
// The sampling profiler's part for a thinker (platform::Phase).
static platform::Phase thinkerPhase(thinker_t* th)
{
    if (!th->thinksAs<mobj_t>())
        return platform::Phase::Sectors;
    return (reinterpret_cast<mobj_t*>(th)->flags & MF_COUNTKILL) ? platform::Phase::Monsters
                                                                 : platform::Phase::Things;
}

static void P_RunThinkers()
{
    thinker_t* currentthinker;

    currentthinker = g_thinkercap.next;
    while (currentthinker != &g_thinkercap) {
        if (currentthinker->isRemoved()) {
            // time to remove it
            currentthinker->next->prev = currentthinker->prev;
            currentthinker->prev->next = currentthinker->next;
            Z_Free(currentthinker);
            P_ThingsChanged();
        } else {
            if (!currentthinker->isStopped()) {
                platform::setPhase(thinkerPhase(currentthinker)); // (HW TEST SAMPLE)
                P_Think(currentthinker);
            }
        }
        currentthinker = currentthinker->next;
    }
    platform::setPhase(platform::Phase::Game);
}

// The same, timed by kind for the FPS counter's log: the clock is read
// only where the kind changes from one thinker to the next (things come
// first, the level's other thinkers after, in runs).
static void P_RunThinkersMeasured()
{
    auto& clock = platform::system();
    auto kindOf = [](thinker_t* th) {
        if (!th->thinksAs<mobj_t>())
            return PerfGamePart::Sectors;
        return (reinterpret_cast<mobj_t*>(th)->flags & MF_COUNTKILL) ? PerfGamePart::Monsters
                                                                     : PerfGamePart::Things;
    };
    PerfGamePart kind = PerfGamePart::Things;
    std::uint64_t since = clock.microseconds();
    int count = 0;
    thinker_t* currentthinker = g_thinkercap.next;
    while (currentthinker != &g_thinkercap) {
        if (currentthinker->isRemoved()) {
            currentthinker->next->prev = currentthinker->prev;
            currentthinker->prev->next = currentthinker->next;
            Z_Free(currentthinker);
            P_ThingsChanged();
        } else if (!currentthinker->isStopped()) {
            const PerfGamePart now = kindOf(currentthinker);
            if (now != kind) {
                const std::uint64_t t = clock.microseconds();
                PERF_AddGamePart(kind, static_cast<std::uint32_t>(t - since), count);
                since = t;
                kind = now;
                count = 0;
            }
            platform::setPhase(thinkerPhase(currentthinker));
            P_Think(currentthinker);
            ++count;
        }
        currentthinker = currentthinker->next;
    }
    PERF_AddGamePart(kind, static_cast<std::uint32_t>(clock.microseconds() - since), count);
    platform::setPhase(platform::Phase::Game);
}


//
// P_Ticker
//

bool P_MenuPausesWorld()
{
    return !G_Session().netgame && M_MenuActive() && !G_DemoPlayback() &&
           players[G_Session().consoleplayer].viewz != 1;
}

void P_Ticker()
{
    int i;

    // run the tic
    if (G_Session().paused)
        return;

    // pause if in menu and at least one tic has been run
    if (P_MenuPausesWorld())
        return;

    const platform::PhaseScope phase(platform::Phase::Game);
    if (PERF_Measuring()) {
        // (Timed by part for the FPS counter's log.)
        auto& clock = platform::system();
        std::uint64_t t = clock.microseconds();
        int players_ = 0;
        for (i = 0; i < MAXPLAYERS; i++)
            if (G_Session().playeringame[i]) {
                P_PlayerThink(&players[i]);
                ++players_;
            }
        PERF_AddGamePart(PerfGamePart::Players,
                         static_cast<std::uint32_t>(clock.microseconds() - t), players_);
        P_RunThinkersMeasured();
        t = clock.microseconds();
        platform::setPhase(platform::Phase::Specials);
        P_UpdateSpecials();
        P_RespawnSpecials();
        PERF_AddGamePart(PerfGamePart::Specials,
                         static_cast<std::uint32_t>(clock.microseconds() - t), 1);
    } else {
        for (i = 0; i < MAXPLAYERS; i++)
            if (G_Session().playeringame[i])
                P_PlayerThink(&players[i]);

        P_RunThinkers();
        platform::setPhase(platform::Phase::Specials);
        P_UpdateSpecials();
        P_RespawnSpecials();
    }

    // for par times
    P_EditLevelState().leveltime++;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(thinker_internal::g_thinkercap, g_thingsGeneration);

} // namespace engine
