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
//	Do all the WAD I/O, get map description,
//	set up initial state and misc. LUTs.
//
//-----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "core/m_memory.h"
#include "core/m_argv.h"
#include "core/per_game.h"
#include "core/z_zone.h"

#include "core/m_swap.h"
#include "core/m_bbox.h"

#include "game/d_cache.h"
#include "game/g_game.h"

#include "sys/i_system.h"
#include "wad/w_wad.h"

#include "core/doomdef.h"
#include "play/p_local.h"
#include "play/p_mbf.h"
#include "render/r_renderer.h"
#include "render/r_interp.h"
#include "sys/i_busy.h"
#include "render/r_sky.h"

#include "sound/s_sound.h"

#include "core/doomstat.h"
#include "game/g_mapinfo.h"
#include "game/g_session.h"
#include "platform/Platform.h"
#include "play/p_rules.h"

namespace engine {


void P_SpawnMapThing(mapthing_t* mthing);


//
// MAP related Lookup tables.
// Store VERTEXES, LINEDEFS, SIDEDEFS, etc.
//
namespace level_internal {
Level g_level;
LevelState g_levelState;
} // namespace level_internal

using level_internal::g_level;


// BLOCKMAP
// Created from axis aligned bounding box
// of the map, a rectangular array of
// blocks of size ...
// Used to speed up collision detection
// by spatial subdivision in 2D.
//
// Blockmap size.
int bmapwidth;
int bmapheight; // size in mapblocks
int* blockmap;
// offsets in blockmap are from here
int* blockmaplump;
// for thing chains
mobj_t** blocklinks;


// REJECT
// For fast sight rejection.
// Speeds up enemy AI by skipping detailed
//  LineOf Sight calculation.
// Without special effect, this could be
//  used as a PVS lookup as well.
//
byte* rejectmatrix;


//
// P_LoadVertexes
//
static void P_LoadVertexes(int lump)
{
    mapvertex_t* data;
    int i;
    mapvertex_t* ml;
    vertex_t* li;

    // Determine number of lumps:
    //  total lump length / vertex record length.
    const int count = W_LumpLength(lump) / sizeof(mapvertex_t);

    // Allocate zone memory for buffer.
    g_level.vertexes = {Z_NewArray<vertex_t>(count, PU_LEVEL), count};

    // Load data into cache.
    data = W_CacheLumpNumAs<mapvertex_t>(lump, PU_STATIC);

    ml = data;
    li = g_level.vertexes;

    // Copy and convert vertex coordinates,
    // internal representation as fixed.
    for (i = 0; i < g_level.vertexes.size(); i++, li++, ml++) {
        li->x = SHORT(ml->x) << FRACBITS;
        li->y = SHORT(ml->y) << FRACBITS;
    }

    // Free buffer memory.
    Z_Free(data);
}


//
// P_LoadSegs
//
static void P_LoadSegs(int lump)
{
    mapseg_t* data;
    int i;
    mapseg_t* ml;
    seg_t* li;
    line_t* ldef;
    int linedef;
    int side;

    const int count = W_LumpLength(lump) / sizeof(mapseg_t);
    g_level.segs = {Z_NewArray<seg_t>(count, PU_LEVEL), count};
    memset(g_level.segs, 0, g_level.segs.size() * sizeof(seg_t));
    data = W_CacheLumpNumAs<mapseg_t>(lump, PU_STATIC);

    ml = data;
    li = g_level.segs;
    for (i = 0; i < g_level.segs.size(); i++, li++, ml++) {
        // (Indices unsigned, as Boom reads them: past 32767 in big maps.)
        li->v1 = &g_level.vertexes[static_cast<unsigned short>(SHORT(ml->v1))];
        li->v2 = &g_level.vertexes[static_cast<unsigned short>(SHORT(ml->v2))];

        li->angle = (SHORT(ml->angle)) << 16;
        li->offset = (SHORT(ml->offset)) << 16;
        linedef = static_cast<unsigned short>(SHORT(ml->linedef));
        ldef = &g_level.lines[linedef];
        li->linedef = ldef;
        side = SHORT(ml->side);
        li->sidedef = &g_level.sides[ldef->sidenum[side]];
        li->frontsector = g_level.sides[ldef->sidenum[side]].sector;
        if (ldef->flags & ML_TWOSIDED)
            li->backsector = g_level.sides[ldef->sidenum[side ^ 1]].sector;
        else
            li->backsector = nullptr;
    }

    Z_Free(data);
}


//
// P_LoadSubsectors
//
static void P_LoadSubsectors(int lump)
{
    mapsubsector_t* data;
    int i;
    mapsubsector_t* ms;
    subsector_t* ss;

    const int count = W_LumpLength(lump) / sizeof(mapsubsector_t);
    g_level.subsectors = {Z_NewArray<subsector_t>(count, PU_LEVEL), count};
    data = W_CacheLumpNumAs<mapsubsector_t>(lump, PU_STATIC);

    ms = data;
    memset(g_level.subsectors, 0, g_level.subsectors.size() * sizeof(subsector_t));
    ss = g_level.subsectors;

    for (i = 0; i < g_level.subsectors.size(); i++, ss++, ms++) {
        ss->numlines = static_cast<unsigned short>(SHORT(ms->numsegs));
        ss->firstline = static_cast<unsigned short>(SHORT(ms->firstseg));
    }

    Z_Free(data);
}


//
// A sector's flat. A map naming a flat no WAD has (the id Deathmatch
// Pack's has a typo) gets the first flat instead: the original games stop
// with an error, the 2024 re-release and today's ports play on.
//
static short P_SectorFlat(const char* name, std::size_t sector)
{
    char text[9] = {};
    std::memcpy(text, name, 8);
    const int flat = R_CheckFlatNumForName(text);
    if (flat >= 0)
        return static_cast<short>(flat);
    I_Printf("P_LoadSectors: sector %zu: no flat %s\n", sector, text);
    return 0;
}

//
// P_LoadSectors
//
static void P_LoadSectors(int lump)
{
    mapsector_t* data;
    int i;
    mapsector_t* ms;
    sector_t* ss;

    const int count = W_LumpLength(lump) / sizeof(mapsector_t);
    g_level.sectors = {Z_NewArray<sector_t>(count, PU_LEVEL), count};
    memset(g_level.sectors, 0, g_level.sectors.size() * sizeof(sector_t));
    data = W_CacheLumpNumAs<mapsector_t>(lump, PU_STATIC);

    ms = data;
    ss = g_level.sectors;
    for (i = 0; i < g_level.sectors.size(); i++, ss++, ms++) {
        ss->floorheight = SHORT(ms->floorheight) << FRACBITS;
        ss->ceilingheight = SHORT(ms->ceilingheight) << FRACBITS;
        ss->floorpic = P_SectorFlat(ms->floorpic, i);
        ss->ceilingpic = P_SectorFlat(ms->ceilingpic, i);
        ss->lightlevel = SHORT(ms->lightlevel);
        ss->special = SHORT(ms->special);
        ss->tag = SHORT(ms->tag);
        ss->thinglist = nullptr;
        ss->heightsec = -1;
        ss->tint = -1;
        ss->floorsky = ss->ceilingsky = -1;
        ss->floorlightsec = -1;
        ss->ceilinglightsec = -1;
        ss->skyline = -1;
    }

    Z_Free(data);
}


//
// P_LoadNodes
//
static void P_LoadNodes(int lump)
{
    mapnode_t* data;
    int i;
    int j;
    int k;
    mapnode_t* mn;
    node_t* no;

    const int count = W_LumpLength(lump) / sizeof(mapnode_t);
    g_level.nodes = {Z_NewArray<node_t>(count, PU_LEVEL), count};
    g_level.nodeBoxes = {Z_NewArray<NodeBoxes>(count, PU_LEVEL), count};
    data = W_CacheLumpNumAs<mapnode_t>(lump, PU_STATIC);

    mn = data;
    no = g_level.nodes;

    for (i = 0; i < g_level.nodes.size(); i++, no++, mn++) {
        no->x = SHORT(mn->x) << FRACBITS;
        no->y = SHORT(mn->y) << FRACBITS;
        no->dx = SHORT(mn->dx) << FRACBITS;
        no->dy = SHORT(mn->dy) << FRACBITS;
        for (j = 0; j < 2; j++) {
            const unsigned child = static_cast<unsigned short>(SHORT(mn->children[j]));
            no->children[j] =
                child & NF_SUBSECTOR_MAP ? (child & ~NF_SUBSECTOR_MAP) | NF_SUBSECTOR : child;
            for (k = 0; k < 4; k++)
                g_level.nodeBoxes[i].bbox[j][k] = SHORT(mn->bbox[j][k]);
        }
    }

    Z_Free(data);
}


//
// P_LoadThings
//
static void P_LoadThings(int lump)
{
    mapthing_t* data;
    int i;
    mapthing_t* mt;
    int numthings;
    boolean spawn;

    data = W_CacheLumpNumAs<mapthing_t>(lump, PU_STATIC);
    numthings = W_LumpLength(lump) / sizeof(mapthing_t);

    mt = data;
    for (i = 0; i < numthings; i++, mt++) {
        spawn = true;

        // Do not spawn cool, new monsters if !commercial
        if (D_Game().gamemode != commercial) {
            switch (mt->type) {
            case 68: // Arachnotron
            case 64: // Archvile
            case 88: // Boss Brain
            case 89: // Boss Shooter
            case 69: // Hell Knight
            case 67: // Mancubus
            case 71: // Pain Elemental
            case 65: // Former Human Commando
            case 66: // Revenant
            case 84: // Wolf SS
                spawn = false;
                break;
            }
        }
        if (spawn == false)
            break;

        // Do spawn all other stuff.
        mt->x = SHORT(mt->x);
        mt->y = SHORT(mt->y);
        mt->angle = SHORT(mt->angle);
        mt->type = SHORT(mt->type);
        mt->options = SHORT(mt->options);

        P_SpawnMapThing(mt);
    }

    Z_Free(data);
}


//
// P_LoadLineDefs
// Also counts secret lines for intermissions.
//
static void P_LoadLineDefs(int lump)
{
    maplinedef_t* data;
    int i;
    maplinedef_t* mld;
    line_t* ld;
    vertex_t* v1;
    vertex_t* v2;

    const int count = W_LumpLength(lump) / sizeof(maplinedef_t);
    g_level.lines = {Z_NewArray<line_t>(count, PU_LEVEL), count};
    memset(g_level.lines, 0, g_level.lines.size() * sizeof(line_t));
    data = W_CacheLumpNumAs<maplinedef_t>(lump, PU_STATIC);

    mld = data;
    ld = g_level.lines;
    for (i = 0; i < g_level.lines.size(); i++, mld++, ld++) {
        ld->flags = SHORT(mld->flags);
        ld->special = SHORT(mld->special);
        ld->tag = SHORT(mld->tag);
        v1 = ld->v1 = &g_level.vertexes[static_cast<unsigned short>(SHORT(mld->v1))];
        v2 = ld->v2 = &g_level.vertexes[static_cast<unsigned short>(SHORT(mld->v2))];
        ld->dx = v2->x - v1->x;
        ld->dy = v2->y - v1->y;

        if (!ld->dx)
            ld->slopetype = ST_VERTICAL;
        else if (!ld->dy)
            ld->slopetype = ST_HORIZONTAL;
        else {
            if (FixedDiv(ld->dy, ld->dx) > 0)
                ld->slopetype = ST_POSITIVE;
            else
                ld->slopetype = ST_NEGATIVE;
        }

        if (v1->x < v2->x) {
            ld->bbox[BOXLEFT] = v1->x;
            ld->bbox[BOXRIGHT] = v2->x;
        } else {
            ld->bbox[BOXLEFT] = v2->x;
            ld->bbox[BOXRIGHT] = v1->x;
        }

        if (v1->y < v2->y) {
            ld->bbox[BOXBOTTOM] = v1->y;
            ld->bbox[BOXTOP] = v2->y;
        } else {
            ld->bbox[BOXBOTTOM] = v2->y;
            ld->bbox[BOXTOP] = v1->y;
        }

        // Unsigned, with 0xFFFF for none (Boom): big maps have more than
        // 32767 sides.
        for (int s = 0; s < 2; ++s) {
            const auto side = static_cast<unsigned short>(SHORT(mld->sidenum[s]));
            ld->sidenum[s] = side == 0xFFFF || side >= g_level.sides.size() ? -1 : side;
        }
        ld->tranlump = -1;

        // A line with no front side stands for a broken map: give it the
        // first sidedef, as MBF does (the original games crash).
        if (ld->sidenum[0] == -1 && g_level.sides.size() > 0) {
            I_Printf("P_LoadLineDefs: line %d has no front side\n", i);
            ld->sidenum[0] = 0;
        }

        if (ld->sidenum[0] != -1)
            ld->frontsector = g_level.sides[ld->sidenum[0]].sector;
        else
            ld->frontsector = nullptr;

        if (ld->sidenum[1] != -1)
            ld->backsector = g_level.sides[ld->sidenum[1]].sector;
        else
            ld->backsector = nullptr;
    }

    Z_Free(data);
}


//
// Whether the map uses Boom's features: a line special the original games
// do not have (past 141, or Boom's 78 and 85 among theirs) or a sector
// type with Boom's flag bits.
//
static bool P_UsesBoomFeatures()
{
    for (const line_t& line : g_level.lines) {
        const int special = static_cast<unsigned short>(line.special);
        if (special > 141 || special == 78 || special == 85)
            return true;
    }
    for (const sector_t& sector : g_level.sectors)
        if (static_cast<unsigned short>(sector.special) >= 32)
            return true;
    return false;
}


//
// A side's texture: Boom maps also name colormaps (242) and translucency
// tables (260) there, and broken maps missing textures; those draw
// nothing (the original games stop with an error). A 64 KB lump that is
// not a texture is returned as -2 - lump (a translucency table).
//
// `missing`: neither a texture nor a lump of the name.
static short P_SideTexture(const char* name, bool& missing)
{
    missing = false;
    const int tex = R_CheckTextureNumForName(name);
    if (tex >= 0)
        return static_cast<short>(tex);
    char text[9] = {};
    std::memcpy(text, name, 8);
    const int lump = W_CheckNumForName(text);
    if (lump >= 0 && W_LumpLength(lump) == 256 * 256)
        return static_cast<short>(-2 - lump);
    missing = lump < 0;
    return 0;
}


//
// P_LoadSideDefs
//
static void P_LoadSideDefs(int lump)
{
    mapsidedef_t* data;
    int i;
    mapsidedef_t* msd;
    side_t* sd;

    const int count = W_LumpLength(lump) / sizeof(mapsidedef_t);
    g_level.sides = {Z_NewArray<side_t>(count, PU_LEVEL), count};
    memset(g_level.sides, 0, g_level.sides.size() * sizeof(side_t));
    data = W_CacheLumpNumAs<mapsidedef_t>(lump, PU_STATIC);

    // What a side's name is (a texture, a translucency table, music, a
    // colormap), worked out once a name: a big map's tens of thousands of
    // sides (Legacy of Rust's MAP13: 60,000) name a few hundred, and each
    // side asked eight lookups, one a walk through the colormaps' names.
    struct NameFacts
    {
        short texture;
        bool missing;
        int music;
        short colormap;
    };
    std::unordered_map<std::uint64_t, NameFacts> facts;
    auto factsOf = [&facts](const char* texture) -> const NameFacts& {
        std::uint64_t key;
        std::memcpy(&key, texture, 8);
        const auto found = facts.find(key);
        if (found != facts.end())
            return found->second;
        char name[9] = {};
        std::memcpy(name, texture, 8);
        NameFacts f{};
        f.texture = P_SideTexture(texture, f.missing);
        // (Names that are music lumps, for the lines naming them.)
        f.music = name[0] == '\0' || name[0] == '-' || R_CheckTextureNumForName(name) >= 0
                      ? -1
                      : W_CheckNumForName(name);
        // (Names that are colormaps, for the lines naming them: 242,
        // ID24's tints.)
        f.colormap = static_cast<short>(R_ColormapNumForName(name));
        return facts.emplace(key, f).first->second;
    };
    auto textureOf = [](const NameFacts& f, const char* texture, int side) {
        if (f.missing) {
            char name[9] = {};
            std::memcpy(name, texture, 8);
            I_Printf("P_LoadSideDefs: side %d: no texture %s\n", side, name);
        }
        return f.texture;
    };

    msd = data;
    sd = g_level.sides;
    std::vector<SideNamesAt> named; // (the sides whose names are more)
    for (i = 0; i < g_level.sides.size(); i++, msd++, sd++) {
        const NameFacts& top = factsOf(msd->toptexture);
        const NameFacts& bottom = factsOf(msd->bottomtexture);
        const NameFacts& mid = factsOf(msd->midtexture);
        sd->textureoffset = SHORT(msd->textureoffset) << FRACBITS;
        sd->rowoffset = SHORT(msd->rowoffset) << FRACBITS;
        sd->toptexture = textureOf(top, msd->toptexture, i);
        sd->bottomtexture = textureOf(bottom, msd->bottomtexture, i);
        SideNames names;
        sd->midtexture = textureOf(mid, msd->midtexture, i);
        if (sd->midtexture < 0) {
            // A translucency table's name (Boom's 260).
            names.tranmaplump = -2 - sd->midtexture;
            sd->midtexture = 0;
        }
        sd->sector = &g_level.sectors[SHORT(msd->sector)];
        names.topmusic = top.music;
        names.bottommusic = bottom.music;
        names.topcolormap = top.colormap;
        names.midcolormap = mid.colormap;
        names.bottomcolormap = bottom.colormap;
        if (names.any())
            named.push_back({i, names});
    }
    const int namedCount = static_cast<int>(named.size());
    g_level.sideNames = {namedCount ? Z_NewArray<SideNamesAt>(namedCount, PU_LEVEL) : nullptr,
                         namedCount};
    std::copy(named.begin(), named.end(), g_level.sideNames.begin());

    Z_Free(data);
}


//
// P_LoadBlockMap
//
// Whether a blockmap is whole: every list inside it, ending, and naming
// lines the map has. (Big maps' overflow the format's 16-bit offsets.)
static bool P_BlockMapValid(const int* bmap, int count)
{
    if (count < 4)
        return false;
    const int width = bmap[2];
    const int height = bmap[3];
    if (width <= 0 || height <= 0 || 4 + width * height > count)
        return false;
    const int lines = g_level.lines.size();
    for (int i = 0; i < width * height; ++i) {
        int at = bmap[4 + i];
        if (at < 4 + width * height || at >= count)
            return false;
        for (; at < count && bmap[at] != -1; ++at)
            if (bmap[at] < 0 || bmap[at] >= lines)
                return false;
        if (at >= count)
            return false;
    }
    return true;
}

// A blockmap built from the lines, for a map whose own is missing or
// broken: each 128-unit block lists the lines crossing it, after the 0 the
// original lists start with. Its length in ints.
static std::size_t P_BuildBlockMap()
{
    // The vertices' extent, in fixed point: whole units below by a shift
    // (as floor() of the double was), and the extent past the origin the
    // same whole number as the double's (the origin is whole).
    fixed_t minx = 0;
    fixed_t miny = 0;
    fixed_t maxx = 0;
    fixed_t maxy = 0;
    for (int i = 0; i < g_level.vertexes.size(); ++i) {
        const fixed_t x = g_level.vertexes[i].x;
        const fixed_t y = g_level.vertexes[i].y;
        if (i == 0 || x < minx)
            minx = x;
        if (i == 0 || x > maxx)
            maxx = x;
        if (i == 0 || y < miny)
            miny = y;
        if (i == 0 || y > maxy)
            maxy = y;
    }
    const int xorg = (minx >> FRACBITS) - 8;
    const int yorg = (miny >> FRACBITS) - 8;
    const int width = ((maxx >> FRACBITS) - xorg) / MAPBLOCKUNITS + 1;
    const int height = ((maxy >> FRACBITS) - yorg) / MAPBLOCKUNITS + 1;
    std::vector<std::vector<int>> lists(static_cast<std::size_t>(width) * height);
    // A line between whole map units (every line of a binary map: its
    // vertices are whole) tested in whole numbers: the same answers as the
    // doubles below (every product under 2^35, so theirs are exact too),
    // without the double the PSP's FPU has not (done in software, four
    // corners a block).
    auto whole = [](fixed_t v) { return (v & (FRACUNIT - 1)) == 0; };
    for (int i = 0; i < g_level.lines.size(); ++i) {
        const line_t& l = g_level.lines[i];
        if (whole(l.v1->x) && whole(l.v1->y) && whole(l.v2->x) && whole(l.v2->y)) {
            const std::int64_t x1 = (l.v1->x >> FRACBITS) - xorg;
            const std::int64_t y1 = (l.v1->y >> FRACBITS) - yorg;
            const std::int64_t x2 = (l.v2->x >> FRACBITS) - xorg;
            const std::int64_t y2 = (l.v2->y >> FRACBITS) - yorg;
            const int bx1 =
                std::clamp(static_cast<int>(std::min(x1, x2)) / MAPBLOCKUNITS, 0, width - 1);
            const int bx2 =
                std::clamp(static_cast<int>(std::max(x1, x2)) / MAPBLOCKUNITS, 0, width - 1);
            const int by1 =
                std::clamp(static_cast<int>(std::min(y1, y2)) / MAPBLOCKUNITS, 0, height - 1);
            const int by2 =
                std::clamp(static_cast<int>(std::max(y1, y2)) / MAPBLOCKUNITS, 0, height - 1);
            const std::int64_t dx = x2 - x1;
            const std::int64_t dy = y2 - y1;
            for (int by = by1; by <= by2; ++by)
                for (int bx = bx1; bx <= bx2; ++bx) {
                    const std::int64_t left = static_cast<std::int64_t>(bx) * MAPBLOCKUNITS - 1;
                    const std::int64_t bottom = static_cast<std::int64_t>(by) * MAPBLOCKUNITS - 1;
                    const std::int64_t right = left + MAPBLOCKUNITS + 2;
                    const std::int64_t top = bottom + MAPBLOCKUNITS + 2;
                    int front = 0;
                    int back = 0;
                    for (const std::int64_t cx : {left, right})
                        for (const std::int64_t cy : {bottom, top}) {
                            const std::int64_t side = dx * (cy - y1) - dy * (cx - x1);
                            front += side >= 0;
                            back += side <= 0;
                        }
                    if (front && back)
                        lists[static_cast<std::size_t>(by) * width + bx].push_back(i);
                }
            continue;
        }
        const double x1 = l.v1->x / double(FRACUNIT) - xorg;
        const double y1 = l.v1->y / double(FRACUNIT) - yorg;
        const double x2 = l.v2->x / double(FRACUNIT) - xorg;
        const double y2 = l.v2->y / double(FRACUNIT) - yorg;
        const int bx1 =
            std::clamp(static_cast<int>(std::min(x1, x2)) / MAPBLOCKUNITS, 0, width - 1);
        const int bx2 =
            std::clamp(static_cast<int>(std::max(x1, x2)) / MAPBLOCKUNITS, 0, width - 1);
        const int by1 =
            std::clamp(static_cast<int>(std::min(y1, y2)) / MAPBLOCKUNITS, 0, height - 1);
        const int by2 =
            std::clamp(static_cast<int>(std::max(y1, y2)) / MAPBLOCKUNITS, 0, height - 1);
        const double dx = x2 - x1;
        const double dy = y2 - y1;
        for (int by = by1; by <= by2; ++by)
            for (int bx = bx1; bx <= bx2; ++bx) {
                // The block, a unit larger, must have corners on both sides
                // of the line (or on it).
                const double left = bx * MAPBLOCKUNITS - 1.0;
                const double bottom = by * MAPBLOCKUNITS - 1.0;
                const double right = left + MAPBLOCKUNITS + 2.0;
                const double top = bottom + MAPBLOCKUNITS + 2.0;
                int front = 0;
                int back = 0;
                for (const double cx : {left, right})
                    for (const double cy : {bottom, top}) {
                        const double side = dx * (cy - y1) - dy * (cx - x1);
                        front += side >= 0;
                        back += side <= 0;
                    }
                if (front && back)
                    lists[static_cast<std::size_t>(by) * width + bx].push_back(i);
            }
    }
    std::size_t total = 4 + lists.size();
    for (const std::vector<int>& list : lists)
        total += list.size() + 2;
    blockmaplump = Z_NewArray<int>(static_cast<int>(total), PU_LEVEL);
    blockmaplump[0] = xorg;
    blockmaplump[1] = yorg;
    blockmaplump[2] = width;
    blockmaplump[3] = height;
    std::size_t at = 4 + lists.size();
    for (std::size_t i = 0; i < lists.size(); ++i) {
        blockmaplump[4 + i] = static_cast<int>(at);
        blockmaplump[at++] = 0;
        for (const int line : lists[i])
            blockmaplump[at++] = line;
        blockmaplump[at++] = -1;
    }
    return total;
}

// A rebuilt blockmap is kept in the game's cache (a big map's takes
// seconds to build on a PSP): for these files, this map and this build of
// the builder.
// A rebuilt blockmap's version: RAISE IT (any other value) whenever what
// is kept changes, its layout or how it is built; an older build's files
// are then deleted (DC_Sweep), not read. tools/cachetest.sh (verify) fails
// until it is raised and the new blockmaps blessed (tests/cache/golden.txt).
// (Once this file's source digest.)
constexpr std::uint64_t kBlockMapVersion = 0x8991f8d2a149fd47ULL;
// What a kept blockmap is (DC_Label: the level's).
static std::string P_BlockMapLabel()
{
    return DC_Label("BLK", G_MapName(G_Session().gameepisode, G_Session().gamemap));
}
[[maybe_unused]] static const bool g_blockMapKind = DC_RegisterKind("BLK", kBlockMapVersion);

static std::uint64_t P_BlockMapKey(int lump)
{
    const std::uint64_t game = DC_Mix(DC_GameKey(), kBlockMapVersion);
    return DC_Mix(game, static_cast<std::uint64_t>(lump));
}

static bool P_ReadCachedBlockMap(std::uint64_t key)
{
    CacheReader in;
    if (!in.open(key, "BLK", P_BlockMapLabel()))
        return false;
    const std::size_t count = in.left() / sizeof(int);
    bool ok = count >= 4 && count < 0x7fffffff && in.left() == count * sizeof(int);
    if (ok) {
        blockmaplump = Z_NewArray<int>(static_cast<int>(count), PU_LEVEL);
        ok = in.read(blockmaplump, count * sizeof(int)) &&
             P_BlockMapValid(blockmaplump, static_cast<int>(count));
        if (!ok)
            Z_Free(blockmaplump);
    }
    in.close(ok);
    return ok;
}

// (In the background: the blockmap stays as it is until the next level's
// Z_FreeTags, which waits for the write first.)
static bool P_WriteCachedBlockMap(std::uint64_t key, std::size_t count)
{
    CacheWriter out;
    if (!out.open(key, "BLK", P_BlockMapLabel(), true))
        return false;
    out.write(blockmaplump, count * sizeof(int));
    return out.close();
}

static void P_LoadBlockMap(int lump)
{
    // The lump's words are unsigned, with 0xFFFF ending a list (Boom).
    const int count = W_LumpLength(lump) / 2;
    auto* words = W_CacheLumpNumAs<short>(lump, PU_STATIC);
    blockmaplump = Z_NewArray<int>(std::max(count, 1), PU_LEVEL);
    for (int i = 0; i < count; i++) {
        const auto w = static_cast<unsigned short>(SHORT(words[i]));
        blockmaplump[i] = i < 4 ? static_cast<short>(w) : w == 0xFFFF ? -1 : w;
    }
    Z_Free(words);
    // (-blockmap, as PrBoom+'s: rebuilt whatever the map's; tests the
    // rebuilt ones' cache.)
    const bool rebuildAll = M_CheckParm("-blockmap") != 0;
    if (rebuildAll || count >= 0x10000 || !P_BlockMapValid(blockmaplump, count)) {
        Z_Free(blockmaplump);
        auto& clock = platform::system();
        const std::uint64_t start = clock.microseconds();
        const std::uint64_t key = P_BlockMapKey(lump);
        if (P_ReadCachedBlockMap(key)) {
            I_Printf(
                "P_LoadBlockMap: the map's blockmap is missing, broken or too big; the rebuilt one "
                "read from the cache in %d ms\n",
                static_cast<int>((clock.microseconds() - start) / 1000));
        } else {
            const std::size_t built = P_BuildBlockMap();
            const auto buildMs = static_cast<int>((clock.microseconds() - start) / 1000);
            const bool kept = P_WriteCachedBlockMap(key, built);
            I_Printf("P_LoadBlockMap: the map's blockmap is missing, broken or too big; rebuilt in "
                     "%d ms%s\n",
                     buildMs, kept ? " (kept for next time)" : "");
        }
    }
    blockmap = blockmaplump + 4;

    g_level.bmaporgx = blockmaplump[0] << FRACBITS;
    g_level.bmaporgy = blockmaplump[1] << FRACBITS;
    bmapwidth = blockmaplump[2];
    bmapheight = blockmaplump[3];

    // clear out mobj chains
    const int cells = bmapwidth * bmapheight;
    blocklinks = Z_NewArray<mobj_t*>(cells, PU_LEVEL);
    std::fill_n(blocklinks, cells, nullptr);
}


//
// P_GroupLines
// Builds sector line lists and subsector sector numbers.
// Finds block bounding boxes for sectors.
//
static void P_GroupLines()
{
    line_t** linebuffer;
    int i;
    int j;
    int total;
    line_t* li;
    sector_t* sector;
    subsector_t* ss;
    seg_t* seg;
    fixed_t bbox[4];
    int block;

    // look up sector number for each subsector
    ss = g_level.subsectors;
    for (i = 0; i < g_level.subsectors.size(); i++, ss++) {
        seg = &g_level.segs[ss->firstline];
        ss->sector = seg->sidedef->sector;
    }

    // count number of lines in each sector
    li = g_level.lines;
    total = 0;
    for (i = 0; i < g_level.lines.size(); i++, li++) {
        total++;
        li->frontsector->linecount++;

        if (li->backsector && li->backsector != li->frontsector) {
            li->backsector->linecount++;
            total++;
        }
    }

    // build line tables for each sector: each sector's lines in the order of
    // the map's (as vanilla's search of all the lines for each sector put
    // them, in one pass over the lines: big maps have tens of thousands of
    // both)
    linebuffer = Z_NewArray<line_t*>(total, PU_LEVEL);
    std::vector<int> filled(static_cast<std::size_t>(g_level.sectors.size()), 0);
    sector = g_level.sectors;
    for (i = 0; i < g_level.sectors.size(); i++, sector++) {
        sector->lines = linebuffer;
        linebuffer += sector->linecount;
    }
    li = g_level.lines;
    for (j = 0; j < g_level.lines.size(); j++, li++) {
        sector_t* front = li->frontsector;
        front->lines[filled[static_cast<std::size_t>(front - g_level.sectors)]++] = li;
        sector_t* back = li->backsector;
        if (back && back != front)
            back->lines[filled[static_cast<std::size_t>(back - g_level.sectors)]++] = li;
    }
    sector = g_level.sectors;
    for (i = 0; i < g_level.sectors.size(); i++, sector++) {
        M_ClearBox(bbox);
        for (j = 0; j < sector->linecount; j++) {
            li = sector->lines[j];
            M_AddToBox(bbox, li->v1->x, li->v1->y);
            M_AddToBox(bbox, li->v2->x, li->v2->y);
        }
        if (filled[static_cast<std::size_t>(i)] != sector->linecount)
            I_Error("P_GroupLines: miscounted");

        // set the degenmobj_t to the middle of the bounding box
        sector->soundorg.x = (bbox[BOXRIGHT] + bbox[BOXLEFT]) / 2;
        sector->soundorg.y = (bbox[BOXTOP] + bbox[BOXBOTTOM]) / 2;

        // adjust bounding box to map blocks
        block = (bbox[BOXTOP] - g_level.bmaporgy + MAXRADIUS) >> MAPBLOCKSHIFT;
        block = block >= bmapheight ? bmapheight - 1 : block;
        sector->blockbox[BOXTOP] = block;

        block = (bbox[BOXBOTTOM] - g_level.bmaporgy - MAXRADIUS) >> MAPBLOCKSHIFT;
        block = block < 0 ? 0 : block;
        sector->blockbox[BOXBOTTOM] = block;

        block = (bbox[BOXRIGHT] - g_level.bmaporgx + MAXRADIUS) >> MAPBLOCKSHIFT;
        block = block >= bmapwidth ? bmapwidth - 1 : block;
        sector->blockbox[BOXRIGHT] = block;

        block = (bbox[BOXLEFT] - g_level.bmaporgx - MAXRADIUS) >> MAPBLOCKSHIFT;
        block = block < 0 ? 0 : block;
        sector->blockbox[BOXLEFT] = block;
    }
}


//
// The reject table, as long as the sectors need: a short or missing one
// (big maps have none) is padded with 0, "maybe visible" (Boom).
//
static void P_LoadReject(int lump)
{
    const int sectors = g_level.sectors.size();
    const int needed = (sectors * sectors + 7) / 8;
    const int length = W_LumpLength(lump);
    // None (an empty lump, as node builders leave for big maps: Legacy of
    // Rust's MAP13, 950 sectors): no table at all, rather than one of
    // zeros (113 KB there) that rejects nothing either.
    if (length == 0) {
        rejectmatrix = nullptr;
        return;
    }
    if (length >= needed) {
        rejectmatrix = W_CacheLumpNumAs<byte>(lump, PU_LEVEL);
        return;
    }
    rejectmatrix = Z_NewArray<byte>(std::max(needed, 1), PU_LEVEL);
    std::memset(rejectmatrix, 0, static_cast<std::size_t>(std::max(needed, 1)));
    if (length > 0) {
        byte* data = W_CacheLumpNumAs<byte>(lump, PU_STATIC);
        std::memcpy(rejectmatrix, data, static_cast<std::size_t>(length));
        Z_Free(data);
    }
}

//
// ZDoom's extended nodes (XNOD, as ZDBSP builds them for maps past the
// original format's limits; Legacy of Rust's MAP13): the NODES lump holds
// the node builder's extra vertices, subsectors, segs and nodes, all with
// 32-bit numbers; SEGS and SSECTORS are empty.
//
static bool P_HasExtendedNodes(int lump)
{
    char magic[4] = {};
    return W_LumpLength(lump) >= 4 && W_ReadLumpPart(lump, 0, 4, magic) == 4 &&
           std::memcmp(magic, "XNOD", 4) == 0;
}

// floor(sqrt(n)): the same as (int)std::sqrt(double(n)) for the n of a
// seg's length (under 2^34: the double's root is rounded once, and none
// falls within that rounding of a whole number), without the double the
// PSP's FPU has not (worked out in software, a seg at a time): the FPU's
// single-float root, put right by whole numbers.
static int P_WholeRoot(std::int64_t n)
{
    // Nearly every seg is shorter than 46340 units: its square fits 31
    // bits, which the FPU turns into a float and back itself; a 64-bit
    // number is a library call each way on the PSP (MAP13's 76,000 segs:
    // most of its nodes' third of a second).
    if (n < (std::int64_t{1} << 31)) {
        const auto m = static_cast<std::uint32_t>(n);
        auto r = static_cast<std::uint32_t>(
            static_cast<std::int32_t>(std::sqrt(static_cast<float>(static_cast<std::int32_t>(m)))));
        // (r stays under 46342: (r + 1) squared fits 32 bits unsigned.)
        while (r * r > m)
            --r;
        while ((r + 1) * (r + 1) <= m)
            ++r;
        return static_cast<int>(r);
    }
    auto r = static_cast<std::int64_t>(std::sqrt(static_cast<float>(n)));
    while (r * r > n)
        --r;
    while ((r + 1) * (r + 1) <= n)
        ++r;
    return static_cast<int>(r);
}

static void P_LoadExtendedNodes(int lump)
{
    // Read 64 KiB at a time, not whole: a big map's lump (Legacy of
    // Rust's MAP13: 2 MB) would take the room its nodes are built in (the
    // PSP-1000's zone, 13 MB). (Each read costs most of a millisecond on a
    // Memory Stick: not many of them.)
    const int length = W_LumpLength(lump);
    std::vector<byte> data(64 * 1024);
    int bufferAt = 0; // where in the lump data[0] is
    int buffered = 0;
    int at = 4;
    // The next `bytes` of the lump (read again from here when they run
    // past what is read), and past them.
    auto take = [&](int bytes) -> const byte* {
        if (at + bytes > length)
            I_Error("P_LoadExtendedNodes: the NODES lump is cut short");
        if (at + bytes > bufferAt + buffered) {
            bufferAt = at;
            buffered =
                W_ReadLumpPart(lump, at, std::min<int>(data.size(), length - at), data.data());
            if (buffered < bytes)
                I_Error("P_LoadExtendedNodes: the NODES lump could not be read");
        }
        const byte* p = &data[static_cast<std::size_t>(at - bufferAt)];
        at += bytes;
        return p;
    };
    auto u8 = [&]() -> unsigned { return *take(1); };
    auto u16 = [&]() -> unsigned {
        const byte* p = take(2);
        return p[0] | (p[1] << 8);
    };
    auto u32 = [&]() -> unsigned {
        const byte* p = take(4);
        return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<unsigned>(p[3]) << 24);
    };

    // 1. The vertices: the map's own (up to orgVerts), then the builder's.
    const unsigned orgVerts = u32();
    const unsigned newVerts = u32();
    if (orgVerts > static_cast<unsigned>(g_level.vertexes.size()))
        I_Error("P_LoadExtendedNodes: more vertices than the map has");
    const int total = static_cast<int>(orgVerts + newVerts);
    auto* vertexes = Z_NewArray<vertex_t>(total, PU_LEVEL);
    std::copy_n(&g_level.vertexes[0], orgVerts, vertexes);
    for (unsigned i = 0; i < newVerts; ++i) {
        vertexes[orgVerts + i].x = static_cast<fixed_t>(u32());
        vertexes[orgVerts + i].y = static_cast<fixed_t>(u32());
    }
    vertex_t* old = &g_level.vertexes[0];
    for (line_t& l : g_level.lines) {
        l.v1 = vertexes + (l.v1 - old);
        l.v2 = vertexes + (l.v2 - old);
    }
    Z_Free(old);
    g_level.vertexes = {vertexes, total};

    // 2. Subsectors: their seg counts, the segs following on.
    const unsigned numSubs = u32();
    if (numSubs < 1)
        I_Error("P_LoadExtendedNodes: no subsectors");
    g_level.subsectors = {Z_NewArray<subsector_t>(static_cast<int>(numSubs), PU_LEVEL),
                          static_cast<int>(numSubs)};
    std::memset(&g_level.subsectors[0], 0, numSubs * sizeof(subsector_t));
    unsigned firstSeg = 0;
    for (unsigned i = 0; i < numSubs; ++i) {
        const unsigned count = u32();
        g_level.subsectors[i].firstline = static_cast<int>(firstSeg);
        g_level.subsectors[i].numlines = static_cast<int>(count);
        firstSeg += count;
    }

    // 3. Segs: vertices, line and side; angle and offset worked out.
    const unsigned numSegs = u32();
    if (numSegs != firstSeg)
        I_Error("P_LoadExtendedNodes: the subsectors and segs do not match");
    g_level.segs = {Z_NewArray<seg_t>(static_cast<int>(numSegs), PU_LEVEL),
                    static_cast<int>(numSegs)};
    std::memset(&g_level.segs[0], 0, numSegs * sizeof(seg_t));
    for (unsigned i = 0; i < numSegs; ++i) {
        seg_t& seg = g_level.segs[i];
        const unsigned v1 = u32();
        const unsigned v2 = u32();
        const unsigned linedef = u16();
        unsigned side = u8();
        if (v1 >= static_cast<unsigned>(total) || v2 >= static_cast<unsigned>(total) ||
            linedef >= static_cast<unsigned>(g_level.lines.size()))
            I_Error("P_LoadExtendedNodes: seg %u is broken", i);
        side = side ? 1 : 0;
        seg.v1 = &vertexes[v1];
        seg.v2 = &vertexes[v2];
        line_t& l = g_level.lines[linedef];
        seg.linedef = &l;
        if (l.sidenum[side] < 0)
            I_Error("P_LoadExtendedNodes: seg %u is on a missing side", i);
        seg.sidedef = &g_level.sides[l.sidenum[side]];
        seg.frontsector = seg.sidedef->sector;
        seg.backsector = (l.flags & ML_TWOSIDED) && l.sidenum[side ^ 1] >= 0
                             ? g_level.sides[l.sidenum[side ^ 1]].sector
                             : nullptr;
        seg.angle = R_PointToAngle2(seg.v1->x, seg.v1->y, seg.v2->x, seg.v2->y);
        const vertex_t* from = side ? l.v2 : l.v1;
        const std::int64_t dx = (seg.v1->x - from->x) >> FRACBITS;
        const std::int64_t dy = (seg.v1->y - from->y) >> FRACBITS;
        seg.offset = P_WholeRoot(dx * dx + dy * dy) << FRACBITS;
    }

    // 4. Nodes: as the original's, but 32-bit children.
    const unsigned numNodes = u32();
    g_level.nodes = {Z_NewArray<node_t>(static_cast<int>(std::max(numNodes, 1u)), PU_LEVEL),
                     static_cast<int>(numNodes)};
    g_level.nodeBoxes = {Z_NewArray<NodeBoxes>(static_cast<int>(std::max(numNodes, 1u)), PU_LEVEL),
                         static_cast<int>(numNodes)};
    for (unsigned i = 0; i < numNodes; ++i) {
        node_t& node = g_level.nodes[i];
        node.x = static_cast<short>(u16()) << FRACBITS;
        node.y = static_cast<short>(u16()) << FRACBITS;
        node.dx = static_cast<short>(u16()) << FRACBITS;
        node.dy = static_cast<short>(u16()) << FRACBITS;
        for (auto& box : g_level.nodeBoxes[i].bbox)
            for (short& v : box)
                v = static_cast<short>(u16());
        for (unsigned& child : node.children) {
            child = u32();
            const unsigned index = child & ~NF_SUBSECTOR;
            if (child & NF_SUBSECTOR ? index >= numSubs : index >= numNodes)
                I_Error("P_LoadExtendedNodes: node %u is broken", i);
        }
    }
}

//
// P_SetupLevel
//
void P_SetupLevel(int episode, int map, int playermask, skill_t skill)
{
    const MemScope owner(MemOwner::Level); // (the C++ heap's blocks it makes)
    int i;
    char lumpname[9];
    int lumpnum;
    // How long each part of loading takes (a log line at the end): reading
    // and building the map, the things in it, the textures read ahead, the
    // hardware renderer's geometry.
    const std::uint64_t began = platform::system().microseconds();
    // (Slow, for a big level: the busy wheel turns in a corner.)
    I_BusyBegin();
    std::uint64_t lap = began;
    auto since = [&lap]() {
        const std::uint64_t now = platform::system().microseconds();
        const auto ms = static_cast<int>((now - lap) / 1000);
        lap = now;
        return ms;
    };

    P_EditLevelState().totalkills = P_EditLevelState().totalitems = P_EditLevelState().totalsecret =
        G_EditSession().wminfo.maxfrags = 0;
    G_EditSession().wminfo.partime = 180;
    for (i = 0; i < MAXPLAYERS; i++) {
        players[i].killcount = players[i].secretcount = players[i].itemcount = 0;
    }

    // Initial height of PointOfView
    // will be set by player think.
    players[G_Session().consoleplayer].viewz = 1;

    // Make sure all sounds are stopped before Z_FreeTags.
    S_Start();


    DC_FinishWrites(); // (the last level's blockmap may still be being written from)
    R_LevelFreed();
    Z_FreeTags(PU_LEVEL, PU_PURGELEVEL - 1);
    Z_GiveBackGrown();            // (the last level's growth, if it is not kept)
    Z_LogUse("before the level"); // (what a level before left: compared)
    M_LogMemory("before the level");


    // UNUSED W_Profile ();
    P_InitThinkers();

    // if working with a devlopment map, reload it
    W_Reload();

    // find map name
    if (D_Game().gamemode == commercial) {
        if (map < 10)
            snprintf(lumpname, sizeof(lumpname), "map0%i", map);
        else
            snprintf(lumpname, sizeof(lumpname), "map%i", map);
    } else {
        lumpname[0] = 'E';
        lumpname[1] = '0' + episode;
        lumpname[2] = 'M';
        lumpname[3] = '0' + map;
        lumpname[4] = 0;
    }

    lumpnum = W_GetNumForName(lumpname);

    P_EditLevelState().leveltime = 0;

    // The map's parts' times, for a second log line: what a big map's
    // load is made of (and of that, in brackets, reading the WADs).
    std::string steps;
    std::uint64_t stepAt = platform::system().microseconds();
    std::uint64_t readAt = W_ReadStats().micros;
    auto step = [&steps, &stepAt, &readAt](const char* name) {
        const std::uint64_t now = platform::system().microseconds();
        const std::uint64_t read = W_ReadStats().micros;
        char text[48];
        std::snprintf(text, sizeof text, "%s%s %d (%d)", steps.empty() ? "" : ", ", name,
                      static_cast<int>((now - stepAt) / 1000),
                      static_cast<int>((read - readAt) / 1000));
        steps += text;
        stepAt = now;
        readAt = read;
    };

    // note: most of this ordering is important
    P_LoadVertexes(lumpnum + ML_VERTEXES);
    step("vertexes");
    P_LoadSectors(lumpnum + ML_SECTORS);
    step("sectors");
    I_BusyTick();
    R_MapSkyFlats(); // (ID24's SKYDEFS: flats drawn as skies)
    P_LoadSideDefs(lumpnum + ML_SIDEDEFS);
    step("sides");

    P_LoadLineDefs(lumpnum + ML_LINEDEFS);
    step("lines");
    I_BusyTick();
    P_DecideLevelRules(P_UsesBoomFeatures());
    if (P_HasExtendedNodes(lumpnum + ML_NODES)) {
        P_LoadExtendedNodes(lumpnum + ML_NODES);
    } else {
        P_LoadSubsectors(lumpnum + ML_SSECTORS);
        P_LoadNodes(lumpnum + ML_NODES);
        P_LoadSegs(lumpnum + ML_SEGS);
    }
    step("nodes");
    // (After the lines: a broken blockmap is rebuilt from them.)
    P_LoadBlockMap(lumpnum + ML_BLOCKMAP);
    step("blockmap");
    I_BusyTick();
    P_LoadReject(lumpnum + ML_REJECT);
    step("reject");
    P_GroupLines();
    step("grouping");
    P_InitSight();
    step("sight tables");
    I_BusyTick();

    G_ResetBodyQueue();
    P_EditLevelState().deathmatch_p = P_EditLevelState().deathmatchstarts;
    const int mapMs = since();
    P_LoadThings(lumpnum + ML_THINGS);
    I_BusyTick();

    // if deathmatch, randomly spawn the active players
    if (G_Session().deathmatch) {
        for (i = 0; i < MAXPLAYERS; i++)
            if (G_Session().playeringame[i]) {
                players[i].mo = nullptr;
                G_DeathMatchSpawnPlayer(i);
            }
    }

    // clear special respawning que
    iquehead = iquetail = 0;

    // set up world state
    P_SpawnSpecials();
    const int thingsMs = since();

    // build subsector connect matrix
    //	UNUSED P_ConnectSubsectors ();

    // preload graphics
    if (G_Session().precache)
        R_PrecacheLevel();

    // (the hardware renderer builds its level geometry)
    const int texturesMs = since();
    R_LevelLoaded();
    // (Frames between tics start again once the level has run a tic.)
    R_InterpLevelLoaded();
    const int geometryMs = since();
    DC_FlushUsed(); // (the cache's files this level read: ORDER.TXT once)
    I_BusyEnd();
    I_Printf("P_SetupLevel: %s loaded in %d ms: map %d, things %d, textures %d, geometry %d\n",
             lumpname, static_cast<int>((lap - began) / 1000), mapMs, thingsMs, texturesMs,
             geometryMs);
    I_Printf("P_SetupLevel: map: %s ms (of it reading)\n", steps.c_str());
    M_LogMemory("with the level");


    //I_Printf ("free memory: 0x%x\n", Z_FreeMemory());
}


//
// P_Init
//
void P_Init()
{
    P_InitSwitchList();
    P_InitPicAnims();
    R_InitSprites(sprnames);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(blocklinks, bmapheight, blockmaplump, rejectmatrix, level_internal::g_levelState,
         level_internal::g_level, blockmap, bmapwidth);

} // namespace engine
