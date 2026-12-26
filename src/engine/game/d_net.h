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
//	Networking stuff.
//
//-----------------------------------------------------------------------------


#pragma once
#include "play/d_player.h"
namespace engine {

// Tic commands kept: the network's window, and how far back a command's
// consistency check looks (it carries the player's x from this many tics
// before: Chocolate Doom's 128, which its players check ours against).
constexpr int BACKUPTICS = 128;

// The tic commands of all players and the network timing. d_net builds
// and exchanges them and the game loop (d_main's -singletics loop too)
// consumes them; changes go through D_EditNet().
struct NetState
{
    int maketic = 0; // the tic that has not had its commands made yet
    int ticdup = 1;  // tics each command is used for (-dup)
    ticcmd_t netcmds[MAXPLAYERS][BACKUPTICS] = {};
};

namespace net_internal {
// Read it through D_Net(), change it through D_EditNet().
extern NetState g_net;
} // namespace net_internal

inline const NetState& D_Net()
{
    return net_internal::g_net;
}
inline NetState& D_EditNet()
{
    return net_internal::g_net;
}

// Sets up the game: a network game (i_net: hosted, joined, its settings
// from the server) or a single player's.
void D_CheckNetGame();

// Makes this player's new tic commands and exchanges them.
void NetUpdate();

// Leaving the game: the others are told (the host's leaving ends it).
void D_QuitNetGame();

// Runs the tics whose commands are all here (at least one).
void TryRunTics();

// How far the time has gone from the last tic run to the next, for a
// frame drawn between them (FRAME RATE 60): 0 to FRACUNIT, FRACUNIT when
// frames are not drawn between tics (render/r_interp).
fixed_t D_FrameFraction();

// Whether the game is coarse turning (a player records a vanilla demo:
// 8-bit turning, Chocolate Doom's lowres_turn).
bool D_LowresTurn();

// PREDICTION (play/p_predict): before the view is drawn, the viewer's place
// predicted with its commands not run yet (a network game's own player,
// with the setting on); R_InterpPredictEnd after it.
struct player_t;
void D_PredictView(const player_t* viewer);

} // namespace engine
