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
//      Refresh/rendering module, shared data struct definitions.
//
//-----------------------------------------------------------------------------


#pragma once

#include <cstdint>
// Screenwidth.
#include "core/doomdef.h"

// Some more or less basic data types
// we depend on.
#include "core/m_fixed.h"
#include "core/m_swap.h"

// We rely on the thinker data struct
// to handle sound origins in sectors.
#include "core/d_think.h"
// SECTORS do store MObjs anyway.
#include "play/p_mobj.h"

namespace engine {


// Silhouette, needed for clipping Segs (mainly)
// and sprites representing things.
constexpr auto SIL_NONE = 0;
constexpr auto SIL_BOTTOM = 1;
constexpr auto SIL_TOP = 2;
constexpr auto SIL_BOTH = 3;

constexpr auto MAXDRAWSEGS = 256;


//
// INTERNAL MAP TYPES
//  used by play and refresh
//

//
// Your plain vanilla vertex.
// Note: transformed values not buffered locally,
//  like some DOOM-alikes ("wt", "WebView") did.
//
struct vertex_t
{
    fixed_t x;
    fixed_t y;
};


// Forward of LineDefs, for Sectors.
struct line_t;

// Each sector has a degenmobj_t in its center
//  for sound origin purposes.
// I suppose this does not handle sound from
//  moving objects (doppler), because
//  position is prolly just buffered, not
//  updated.
struct degenmobj_t
{
    thinker_t thinker; // not used for anything
    fixed_t x;
    fixed_t y;
    fixed_t z;
};

//
// The SECTORS record, at runtime.
// Stores things/mobjs.
//
struct sector_t
{
    // What the view reads of each sector it draws, side by side at the
    // start (64 bytes on the PSP, its data cache's line): spread over the
    // whole record, each sector the 3D walk met cost it three or four
    // lines from memory. (Fields are saved by name: their order is free.)
    fixed_t floorheight;
    fixed_t ceilingheight;
    short floorpic;
    short ceilingpic;
    short lightlevel;

    // Boom (242): the colormaps a view in a sector drawn with this one's
    // heights has below its floor, between, and above its ceiling (0 the
    // usual; bottommap, midmap and topmap, below). ID24: the colormap
    // everything in it is drawn with (2075 and its line specials; -1: the
    // view's).
    short tint;

    // Boom: the sector whose heights it is drawn with (242), whose light
    // its floor and its ceiling have (213, 261); -1 for none.
    int heightsec;
    int floorlightsec;
    int ceilinglightsec;

    // if == validcount, already checked
    int validcount;

    // list of mobjs in sector
    mobj_t* thinglist;

    // Boom: how far its floor and ceiling textures have scrolled (see
    // p_scroll.h).
    fixed_t floor_xoffs;
    fixed_t floor_yoffs;
    fixed_t ceiling_xoffs;
    fixed_t ceiling_yoffs;
    // ID24 (2051-2056): how far its floor and ceiling textures are turned.
    angle_t floor_rotation;
    angle_t ceiling_rotation;

    // ID24's SKYDEFS flatmapping: the sky its floor or ceiling (now the sky
    // flat) shows, or -1 for the level's.
    short floorsky;
    short ceilingsky;

    // Boom: the line giving its sky (271, 272); -1 for none.
    int skyline;

    short special;
    short tag;

    // 0 = untraversed, 1,2 = sndlines -1
    int soundtraversed;

    // thing that made a sound (or null)
    mobj_t* soundtarget;

    // mapblock bounding box for height changes
    int blockbox[4];

    // origin for any sounds played by the sector
    degenmobj_t soundorg;

    // thinker_t for reversable actions: on Boom maps the floor's (see
    // P_FloorData), the ceiling's being ceilingdata.
    void* specialdata;
    void* ceilingdata;

    // Boom's generalized stairs: the sectors a staircase is building
    // (-2 building, -1 done, 0 free) and its neighbours in it.
    int stairlock;
    int prevsec;
    int nextsec;

    // Boom: its floor's friction and step factor (see p_scroll.h).
    int friction;
    int movefactor;

    // Boom (242): see tint.
    short bottommap;
    short midmap;
    short topmap;

    int linecount;
    struct line_t** lines; // [linecount] size
};


//
// The SideDef.
//

struct side_t
{
    // add this to the calculated texture column
    fixed_t textureoffset;

    // add this to the calculated texture top
    fixed_t rowoffset;

    // Texture indices.
    // We do not maintain names here.
    short toptexture;
    short bottomtexture;
    short midtexture;

    // Sector the SideDef is facing.
    sector_t* sector;

    // (What else its texture names are, for the few lines that read them:
    // SideNames, P_SideNames. A big map has tens of thousands of sides.)
};

// What a side's texture names are besides textures, read by the specials of
// its line (at setup, or as they act): kept for the sides that have any
// (Level::sideNames), -1 each otherwise.
struct SideNames
{
    // The colormaps its texture names are (Boom's 242 and ID24's tint lines
    // name colormaps there).
    short topcolormap = -1;
    short bottomcolormap = -1;
    short midcolormap = -1;
    // The lumps its upper and lower texture names are when they are no
    // texture (ID24's music changers name music there).
    int topmusic = -1;
    int bottommusic = -1;
    // Boom: a translucency table named for its middle texture (260).
    int tranmaplump = -1;

    bool any() const
    {
        return topcolormap >= 0 || bottomcolormap >= 0 || midcolormap >= 0 || topmusic >= 0 ||
               bottommusic >= 0 || tranmaplump >= 0;
    }
};

struct SideNamesAt
{
    int side;
    SideNames names;
};


//
// Move clipping aid for LineDefs.
//
enum slopetype_t : std::uint8_t // (a byte: line_t's room after its tag)
{
    ST_HORIZONTAL,
    ST_VERTICAL,
    ST_POSITIVE,
    ST_NEGATIVE
};


struct line_t
{
    // Vertices, from v1 to v2.
    vertex_t* v1;
    vertex_t* v2;

    // Precalculated v2 - v1 for side checking.
    fixed_t dx;
    fixed_t dy;

    // Animation related.
    short flags;
    short special;
    short tag;

    // To aid move clipping. (Here, and translucent: the two bytes after the
    // tag, not 8 of their own: a big map has tens of thousands of lines.)
    slopetype_t slopetype;

    // Boom: its middle texture is translucent (260); the table: tranlump.
    bool translucent;

    // Visual appearance: SideDefs.
    //  sidenum[1] will be -1 if one sided
    int sidenum[2];

    // Neat. Another bounding box, for the extent
    //  of the LineDef.
    fixed_t bbox[4];

    // Front and back sector.
    // Note: redundant? Can be retrieved from SideDefs.
    sector_t* frontsector;
    sector_t* backsector;

    // if == validcount, already checked
    int validcount;

    // thinker_t for reversable actions
    void* specialdata;

    // Boom: its middle texture is translucent (260): -1 no, else the
    // table's lump (R_TranMap).
    int tranlump;
};


//
// A SubSector.
// References a Sector.
// Basically, this is a list of LineSegs,
//  indicating the visible walls that define
//  (all or some) sides of a convex BSP leaf.
//
struct subsector_t
{
    sector_t* sector;
    int numlines;
    int firstline;
};


//
// The LineSeg.
//
struct seg_t
{
    vertex_t* v1;
    vertex_t* v2;

    fixed_t offset;

    angle_t angle;

    side_t* sidedef;
    line_t* linedef;

    // Sector references.
    // Could be retrieved from linedef, too.
    // backsector is nullptr for one sided lines
    sector_t* frontsector;
    sector_t* backsector;
};


//
// BSP node.
//
struct node_t
{
    // Partition line.
    fixed_t x;
    fixed_t y;
    fixed_t dx;
    fixed_t dy;

    // If NF_SUBSECTOR its a subsector.
    unsigned children[2];
};

// A node's children's bounding boxes, apart from it (Level::nodeBoxes, the
// same order): a walk down the tree (sight, a point's subsector) reads only
// the nodes, 24 bytes each, and the 3D view's walk these too. In whole map
// units, as every node format stores them; P_NodeBox gives one in fixed
// point.
struct NodeBoxes
{
    short bbox[2][4];
};


// posts are runs of non masked source pixels
//
// In the lump each post is followed by a pad byte, `length` pixels and
// another pad byte; the accessors below walk that layout.
struct post_t
{
    byte topdelta; // 0xff is the last post in a column
    byte length;   // number of pixels

    static constexpr byte kEnd = 0xff;

    bool isEnd() const { return topdelta == kEnd; }
    byte* pixels() { return reinterpret_cast<byte*>(this) + 3; }
    const byte* pixels() const { return reinterpret_cast<const byte*>(this) + 3; }
    post_t* next() { return reinterpret_cast<post_t*>(reinterpret_cast<byte*>(this) + length + 4); }
    const post_t* next() const
    {
        return reinterpret_cast<const post_t*>(reinterpret_cast<const byte*>(this) + length + 4);
    }
    // The post whose pixels() is `pixels`.
    static post_t* fromPixels(byte* pixels) { return reinterpret_cast<post_t*>(pixels - 3); }
};

// column_t is a list of 0 or more post_t, (byte)-1 terminated
using column_t = post_t;


// PC direct to screen pointers
//B UNUSED - keep till detailshift in r_draw.c resolved
//extern byte*	destview;
//extern byte*	destscreen;


//
// OTHER TYPES
//

// This could be wider for >8 bit display.
// Indeed, true color support is posibble
//  precalculating 24bpp lightmap/colormap LUT.
//  from darkening PLAYPAL to all black.
// Could even us emore than 32 levels.
using lighttable_t = byte;


//
// ?
//
struct drawseg_t
{
    seg_t* curline;
    int x1;
    int x2;

    fixed_t scale1;
    fixed_t scale2;
    fixed_t scalestep;

    // 0=none, 1=bottom, 2=top, 3=both
    int silhouette;

    // do not clip sprites above this
    fixed_t bsilheight;

    // do not clip sprites below this
    fixed_t tsilheight;

    // Pointers to lists for sprite clipping,
    //  all three adjusted so [x1] is first value.
    short* sprtopclip;
    short* sprbottomclip;
    short* maskedtexturecol;
};


// Patches.
// A patch holds one or more columns.
// Patches are used for sprites and all masked pictures,
// and we compose textures from the TEXTURE1/2 lists
// of patches.
struct patch_t
{
    short width; // bounding box size
    short height;
    short leftoffset; // pixels to the left of origin
    short topoffset;  // pixels below the origin
    int columnofs[8]; // only [width] used
    // the [0] is &columnofs[width]

    // First post of column x (0 <= x < width).
    post_t* column(int x)
    {
        return reinterpret_cast<post_t*>(reinterpret_cast<byte*>(this) + LONG(columnofs[x]));
    }
    const post_t* column(int x) const
    {
        return reinterpret_cast<const post_t*>(reinterpret_cast<const byte*>(this) +
                                               LONG(columnofs[x]));
    }
};


// A vissprite_t is a thing
//  that will be drawn during a refresh.
// I.e. a sprite object that is partly visible.
struct vissprite_t
{
    // Doubly linked list.
    struct vissprite_t* prev;
    struct vissprite_t* next;

    int x1;
    int x2;

    // for line side calculation
    fixed_t gx;
    fixed_t gy;

    // global bottom / top for silhouette clipping
    fixed_t gz;
    fixed_t gzt;

    // horizontal position of x1
    fixed_t startfrac;

    fixed_t scale;

    // negative if flipped
    fixed_t xiscale;

    fixed_t texturemid;
    int patch;

    // for color translation and shadow draw,
    //  maxbright frames as well
    lighttable_t* colormap;

    int mobjflags;

    // Colours remapped (a player's, an ID24 thing's), or null; drawn
    // through a translucency table: its lump (ID24's frames), -1 for the
    // usual one (Boom's translucent things), -2 for none.
    const byte* translation;
    int tranmap;
};


//
// Sprites are patches with a special naming convention
//  so they can be recognized by R_InitSprites.
// The base name is NNNNFx or NNNNFxFx, with
//  x indicating the rotation, x = 0, 1-7.
// The sprite and frame specified by a thing_t
//  is range checked at run time.
// A sprite is a patch_t that is assumed to represent
//  a three dimensional object and may have multiple
//  rotations pre drawn.
// Horizontal flipping is used to save space,
//  thus NNNNF2F5 defines a mirrored patch.
// Some sprites will only have one picture used
// for all views: NNNNF0
//
struct spriteframe_t
{
    // If false use 0 for any position.
    // Note: as eight entries are available,
    //  we might as well insert the same name eight times.
    int rotate; // -1: unknown (while loading), 0: single view, 1: 8 rotations

    // Lump to use for view angles 0-7.
    short lump[8];

    // Flip bit (1 = flip) to use for view angles 0-7.
    byte flip[8];
};


//
// A sprite definition:
//  a number of animation frames.
//
struct spritedef_t
{
    int numframes;
    spriteframe_t* spriteframes;
};


//
// Now what is a visplane, anyway?
//
struct visplane_t
{
    fixed_t height;
    int picnum;
    int lightlevel;
    fixed_t xoffs; // Boom's scrolled flats
    fixed_t yoffs;
    const lighttable_t* colormap; // its sector's (ID24's tint) or the view's
    angle_t rotation;             // ID24's flat rotation
    int minx;
    int maxx;

    // Column x is stored at [x + 1]: R_DrawPlanes reads one column past
    // each end ([minx-1], [maxx+1]). Vanilla indexed these arrays at -1 and
    // SCREENWIDTH and relied on padding fields next to them; the border
    // entries now belong to the arrays. Rows of 16 bits (NATIVE's full
    // view reaches row 271), SCREENWIDTH + 2 of them (r_plane.cpp's
    // g_planeRows); kNoRow: the column is not in the plane.
    static constexpr unsigned short kNoRow = 0xffff;
    unsigned short* top = nullptr;
    unsigned short* bottom = nullptr;
};

} // namespace engine
