// SPDX-License-Identifier: GPL-2.0-or-later
//
// Bots' knowledge of the map (b_bot.h): where a marine can stand, as a grid
// of cells built when a level with bots is first played, and paths over it.
// Built only from reading the level: the game is never changed. What moves
// (doors, lifts) is read as a path is looked for: a closed door or a
// raised lift blocks unless it is one a player opens (USE on a door with
// no key, a switch lowering a lift: then it costs a wait); lines that end
// the level or teleport once block. A teleporter a player sets off each
// time (WR) is not crossed from its front either: a path jumps through it,
// from the cells in front of its line to the one it sends a player to.
#pragma once

#include "core/m_fixed.h"
#include "core/tables.h"

#include <vector>

namespace engine {

struct NavPoint
{
    fixed_t x = 0;
    fixed_t y = 0;
    // A point just past a teleporter's line, walked to from the point
    // before it (in front of the line): crossing the line is the jump, the
    // point after it in the cell the player arrives in.
    bool teleport = false;
};

// The grid of the level being played, built if it is not yet (cheap once
// it is; true: built now, as part of loading the level).
bool NAV_Prepare();

// Paths are looked for a part at a time, NAV_Work doing a tic's share (a
// whole search at once could take tens of milliseconds on a PSP): asked for
// by an owner (a player slot), one at a time, the owners' in turn.
enum class NavResult
{
    None,    // nothing asked for
    Pending, // being looked for
    Reached, // a path to the goal
    Partial, // the goal not reached: a path to where it got closest (or none)
};

// A path from (x, y) towards (goalX, goalY) asked for (one an owner asked
// for before and has not had is dropped).
void NAV_Request(int owner, fixed_t x, fixed_t y, fixed_t goalX, fixed_t goalY);
void NAV_Cancel(int owner);

// Where the owner's path is; done (Reached, Partial): it is given (the
// points to walk through, the first the next) and the owner's slot cleared.
NavResult NAV_Poll(int owner, std::vector<NavPoint>& path);

// Looks for paths, at most `budget` cells looked at.
void NAV_Work(int budget);

// Whether walking straight from one point to another stays on cells that
// can be walked, without a wall, ledge or closed door between.
bool NAV_StraightWalk(fixed_t x0, fixed_t y0, fixed_t x1, fixed_t y1);

// A door (opened by USE, no key) or lift switch in reach ahead of a player
// at (x, y) facing `facing` that is shut now and still: its line (-1:
// none).
int NAV_UseAhead(fixed_t x, fixed_t y, angle_t facing);

// A cell to walk to, picked by `pick` (any number: the same number, the
// same cell): somewhere on the map that can be stood in. False: none.
bool NAV_SomeCell(unsigned pick, NavPoint& point);

} // namespace engine
