// SPDX-License-Identifier: GPL-2.0-or-later
//
// PREDICTION: in a network game, where your own player is going, for the
// view alone. A lockstep game runs a tic once every player's command for it
// has come, so your own moves come back a ping late; before a frame is
// drawn, your player is moved on with the commands you made that the game
// has not run yet (only its movement: the thrust, the turn, the slide along
// walls, the fall, the view's height; no line crossed sets anything off,
// nothing is picked up, no sound), the place it reaches kept, and
// everything put back as it was: the player, its thing (and its place in
// the sector's and the blockmap's lists), and what the move code leaves in
// its globals for the next tic. The game itself never changes: every
// console stays in step, demos and saved games are the same.
//
#pragma once

#include "core/d_ticcmd.h"
#include "core/m_fixed.h"
#include "core/tables.h"

namespace engine {

struct player_t;

// Whether a prediction is being run (the move code leaves out what only
// the game's own tics may do).
bool P_Predicting();

// Where `player` is after the `count` commands (and after all but the last
// of them: a frame drawn between tics goes from that to this). False when
// there is nothing to predict: no commands, the player dead or not there,
// or held still after a teleport.
struct PredictedPlace
{
    fixed_t x, y, viewz;
    angle_t angle;
};
bool P_PredictPlayer(player_t* player, const ticcmd_t* cmds, int count, PredictedPlace& before,
                     PredictedPlace& after);

} // namespace engine
