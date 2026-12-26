// SPDX-License-Identifier: GPL-2.0-or-later
//
// Frame interpolation (FRAME RATE 60, video_interpolate): frames drawn
// between the game's tics, 35 a second, with what moves drawn part way
// from where it was as the last tic began to where that tic left it. The
// view, the things, the weapon, moving floors and ceilings and scrolling
// walls and flats follow.
//
// Drawing only: the game's state is never changed for good. Things and the
// view are placed where they are read for drawing (R_InterpThing,
// R_InterpView, R_InterpPSprite); heights and texture offsets, read all
// over both renderers, are put in place for the view's drawing alone
// (R_InterpBeginFrame to R_InterpEndFrame) and the real ones put back
// before anything else can read them (InterpPause, around NetUpdate).
// Demos, network games and saved games are the same either way.
//
// Nothing is drawn part way across a jump: a level loaded or a game
// loaded, a teleport, a thing or player that is new, a floor that moves
// further in a tic than any mover does. Those are drawn where they are.
//
#pragma once

#include "core/m_fixed.h"
#include "core/tables.h"

namespace engine {

struct mobj_t;
struct player_t;

// Called by P_SetupLevel: the level's things, sectors and sides are new,
// nothing is drawn part way until it has run a tic.
void R_InterpLevelLoaded();

// Called before each tic the game runs: where everything is, the start of
// the movement the tic's frames are drawn along. (Nothing with the setting
// off.)
void R_InterpStoreTic();

// Whether frames are drawn between tics now: the setting is on, a level
// is being played and its last tic moved it (not paused, no menu holding a
// single player's game, no automap). The main loop then draws a frame
// whenever no tic is due instead of waiting for the next.
bool R_InterpBetweenTics();

// Around the drawing of the view: fraction is how far the time has gone
// from the last tic to the next (0 to FRACUNIT; FRACUNIT draws everything
// where it is, as without the setting).
void R_InterpBeginFrame(fixed_t fraction);
void R_InterpEndFrame();

// For code the view's drawing calls that reads the game's state for the
// game (NetUpdate: this player's commands, the bots'): the real heights
// and offsets while it lives.
class InterpPause
{
public:
    InterpPause();
    ~InterpPause();
    InterpPause(const InterpPause&) = delete;
    InterpPause& operator=(const InterpPause&) = delete;

private:
    bool paused_;
};

// Where a thing is drawn this frame.
struct InterpPlace
{
    fixed_t x, y, z;
    angle_t angle;
};
InterpPlace R_InterpThing(const mobj_t* thing);

// Where a player's view is this frame (its thing's place, viewz for z).
InterpPlace R_InterpView(const player_t* player);

// PREDICTION (play/p_predict): round the view's drawing, the place a
// player's view is predicted at, after all but the last command made and
// after all (a frame between tics is drawn part way from one to the other).
// Its own thing is then not drawn (the view is elsewhere).
void R_InterpPredict(const player_t* player, const InterpPlace& before, const InterpPlace& after);
void R_InterpPredictEnd();
bool R_InterpHidden(const mobj_t* thing);

// Where a player's weapon (psprite) is drawn this frame.
void R_InterpPSprite(const player_t* player, int which, fixed_t& sx, fixed_t& sy);

} // namespace engine
