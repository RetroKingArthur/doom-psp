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
//	Map Objects, MObj, definition and handling.
//
//-----------------------------------------------------------------------------


#pragma once
// Basics.
#include "core/tables.h"
#include "core/m_fixed.h"

// We need the thinker_t stuff.
#include "core/d_think.h"

// We need the WAD data structure for Map things,
// from the THINGS lump.
#include "core/doomdata.h"

// States are tied to finite states are
//  tied to animation frames.
// Needs precompiled tables/data structures.
#include "core/info.h"

namespace engine {


//
// NOTES: mobj_t
//
// mobj_ts are used to tell the refresh where to draw an image,
// tell the world simulation when objects are contacted,
// and tell the sound driver how to position a sound.
//
// The refresh uses the next and prev links to follow
// lists of things in sectors as they are being drawn.
// The sprite, frame, and angle elements determine which patch_t
// is used to draw the sprite if it is visible.
// The sprite and frame values are allmost allways set
// from state_t structures.
// The statescr.exe utility generates the states.h and states.c
// files that contain the sprite/frame numbers from the
// statescr.txt source file.
// The xyz origin point represents a point at the bottom middle
// of the sprite (between the feet of a biped).
// This is the default origin position for patch_ts grabbed
// with lumpy.exe.
// A walking creature will have its z equal to the floor
// it is standing on.
//
// The sound code uses the x,y, and subsector fields
// to do stereo positioning of any sound effited by the mobj_t.
//
// The play simulation uses the blocklinks, x,y,z, radius, height
// to determine when mobj_ts are touching each other,
// touching lines in the map, or hit by trace lines (gunshots,
// lines of sight, etc).
// The mobj_t->flags element has various bit flags
// used by the simulation.
//
// Every mobj_t is linked into a single sector
// based on its origin coordinates.
// The subsector_t is found with R_PointInSubsector(x,y),
// and the sector_t can be found with subsector->sector.
// The sector links are only used by the rendering code,
// the play simulation does not care about them at all.
//
// Any mobj_t that needs to be acted upon by something else
// in the play world (block movement, be shot, etc) will also
// need to be linked into the blockmap.
// If the thing has the MF_NOBLOCK flag set, it will not use
// the block links. It can still interact with other things,
// but only as the instigator (missiles will run into other
// things, but nothing can run into a missile).
// Each block in the grid is 128*128 units, and knows about
// every line_t that it contains a piece of, and every
// interactable mobj_t that has its origin contained.
//
// A valid mobj_t is a mobj_t that has the proper subsector_t
// filled in for its xy coordinates and is linked into the
// sector from which the subsector was made, or has the
// MF_NOSECTOR flag set (the subsector_t needs to be valid
// even if MF_NOSECTOR is set), and is linked into a blockmap
// block or has the MF_NOBLOCKMAP flag set.
// Links should only be modified by the P_[Un]SetThingPosition()
// functions.
// Do not change the MF_NO? flags while a thing is valid.
//
// Any questions?
//

//
// Misc. mobj flags
//
enum mobjflag_t
{
    // Call P_SpecialThing when touched.
    MF_SPECIAL = 1,
    // Blocks.
    MF_SOLID = 2,
    // Can be hit.
    MF_SHOOTABLE = 4,
    // Don't use the sector links (invisible but touchable).
    MF_NOSECTOR = 8,
    // Don't use the blocklinks (inert but displayable)
    MF_NOBLOCKMAP = 16,

    // Not to be activated by sound, deaf monster.
    MF_AMBUSH = 32,
    // Will try to attack right back.
    MF_JUSTHIT = 64,
    // Will take at least one step before attacking.
    MF_JUSTATTACKED = 128,
    // On level spawning (initial position),
    //  hang from ceiling instead of stand on floor.
    MF_SPAWNCEILING = 256,
    // Don't apply gravity (every tic),
    //  that is, object will float, keeping current height
    //  or changing it actively.
    MF_NOGRAVITY = 512,

    // Movement flags.
    // This allows jumps from high places.
    MF_DROPOFF = 0x400,
    // For players, will pick up items.
    MF_PICKUP = 0x800,
    // Player cheat. ???
    MF_NOCLIP = 0x1000,
    // Player: keep info about sliding along walls.
    MF_SLIDE = 0x2000,
    // Allow moves to any height, no gravity.
    // For active floaters, e.g. cacodemons, pain elementals.
    MF_FLOAT = 0x4000,
    // Don't cross lines
    //   ??? or look at heights on teleport.
    MF_TELEPORT = 0x8000,
    // Don't hit same species, explode on block.
    // Player missiles as well as fireballs of various kinds.
    MF_MISSILE = 0x10000,
    // Dropped by a demon, not level spawned.
    // E.g. ammo clips dropped by dying former humans.
    MF_DROPPED = 0x20000,
    // Use fuzzy draw (shadow demons or spectres),
    //  temporary player invisibility powerup.
    MF_SHADOW = 0x40000,
    // Flag: don't bleed when shot (use puff),
    //  barrels and shootable furniture shall not bleed.
    MF_NOBLOOD = 0x80000,
    // Don't stop moving halfway off a step,
    //  that is, have dead bodies slide down all the way.
    MF_CORPSE = 0x100000,
    // Floating to a height for a move, ???
    //  don't auto float to target's height.
    MF_INFLOAT = 0x200000,

    // On kill, count this enemy object
    //  towards intermission kill total.
    // Happy gathering.
    MF_COUNTKILL = 0x400000,

    // On picking up, count this item object
    //  towards intermission item total.
    MF_COUNTITEM = 0x800000,

    // Special handling: skull in flight.
    // Neither a cacodemon nor a missile.
    MF_SKULLFLY = 0x1000000,

    // Don't spawn this object
    //  in death match mode (e.g. key cards).
    MF_NOTDMATCH = 0x2000000,

    // Player sprites in multiplayer modes are modified
    //  using an internal color lookup table for re-indexing.
    // If 0x4 0x8 or 0xc,
    //  use a translation table for player colormaps
    MF_TRANSLATION = 0xc000000,
    // Hmm ???.
    MF_TRANSSHIFT = 26
};


// Map Object definition.
// mobj_t::intflags: A_LineEffect has run its line (MBF); a touchy thing
// has come to rest (it goes off when touched).
constexpr int MIF_LINEDONE = 1;
constexpr int MIF_ARMED = 2;
// MBF: tipping off a ledge (torque); moved by a scroller or pusher this
// tic (MBF21 lets those carry things off ledges).
constexpr int MIF_FALLING = 4;
constexpr int MIF_SCROLLING = 8;

// MBF's torque: how fast a thing tips off a ledge builds up in gears.
constexpr int OVERDRIVE = 6;
constexpr int MAXGEAR = OVERDRIVE + 16;

// MBF's thing flags, in bits the original games left unused (TOUCHY,
// BOUNCES and FRIEND in DEHACKED).
constexpr int MF_TOUCHY = 0x10000000;
constexpr int MF_BOUNCES = 0x20000000;
constexpr int MF_FRIEND = 0x40000000;
// Boom: drawn translucent (two-thirds the sprite, through the TRANMAP).
constexpr int MF_TRANSLUCENT = static_cast<int>(0x80000000u);

struct mobj_t
{
    static constexpr ThinkerKind kThinkerKind = ThinkerKind::Mobj;

    // List: thinker links.
    thinker_t thinker;

    // Info for drawing: position. (Thinker and position first: a sound's
    // origin, degenmobj_t, is read through them.)
    fixed_t x;
    fixed_t y;
    fixed_t z;
    angle_t angle; // orientation

    // (Next to the position: R_InterpStoreTic copies it each tic.)
    // Drawing only (FRAME RATE 60, render/r_interp): where it was as the
    // last tic began, for the frames drawn between tics. No part of the
    // game: never saved, hashed or read by the playsim. drawtic says which
    // tic they were kept for (0, as spawned: none).
    fixed_t drawfromx;
    fixed_t drawfromy;
    fixed_t drawfromz;
    angle_t drawfromangle;
    unsigned drawtic;

    // (What P_MobjThinker reads of a thing at rest, every tic, next to
    // each other: one or two cache lines for it, where they were spread
    // over three. Only the order in memory: savegames write the fields by
    // name.)
    // Momentums, used to update position.
    fixed_t momx;
    fixed_t momy;
    fixed_t momz;
    fixed_t floorz;
    int flags;
    int intflags; // engine-internal (MIF_*)
    int health;
    int tics; // state tic counter
    const state_t* state;
    const mobjinfo_t* info; // &mobjinfo[mobj->type]
    struct subsector_t* subsector;
    fixed_t dropoffz; // the lowest floor under its edges (MBF's ledges)
    // Additional info record for player avatars only.
    // Only valid if type == MT_PLAYER
    struct player_t* player;

    // More list: links in sector (if needed)
    struct mobj_t* snext;
    struct mobj_t* sprev;

    //More drawing info: to determine current sprite.
    spritenum_t sprite; // used to find patch_t and flip value
    int frame;          // might be ORed with FF_FULLBRIGHT

    // Interaction info, by BLOCKMAP.
    // Links in blocks (if needed).
    struct mobj_t* bnext;
    struct mobj_t* bprev;

    // The closest interval over all contacted Sectors (floorz above).
    fixed_t ceilingz;

    // For movement checking.
    fixed_t radius;
    fixed_t height;

    // If == validcount, already checked.
    int validcount;

    mobjtype_t type;

    int flags2; // MBF21's (MF2_*), from its mobjinfo_t at spawn
    // MBF: the enemy it fought before its current one, and how long until
    // it looks for a better target.
    struct mobj_t* lastenemy;
    int pursuecount;
    int strafecount; // MBF's backing off: tics left facing the target
    int gear;        // MBF's torque gear

    // Movement direction, movement generation (zig-zagging).
    int movedir;   // 0-7
    int movecount; // when 0, select a new dir

    // Thing being chased/attacked (or nullptr),
    // also the originator for missiles.
    struct mobj_t* target;

    // Reaction time: if non 0, don't attack yet.
    // Used by player to freeze a bit after teleporting.
    int reactiontime;

    // If >0, the target will be chased
    // no matter what (even if shot)
    int threshold;

    // Player number last looked for.
    int lastlook;

    // For nightmare respawn.
    mapthing_t spawnpoint;

    // Thing being chased/attacked for tracers.
    struct mobj_t* tracer;


    // Drawing only, as those: blood's colour, its bleeder's Blood color
    // (mobjinfo_t::bloodcolor; 0: red, as drawn). Not saved: blood lasts
    // under a second.
    int bloodcolor;
};

} // namespace engine
