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
//  Sky rendering. The DOOM sky is a texture map like any
//  wall, wrapping around. A 1024 columns equal 360 degrees.
//  The default sky map is 256 columns and repeats 4 times
//  on a 320 screen?
//
//
//-----------------------------------------------------------------------------

// Needed for FRACUNIT.
#include "core/m_fixed.h"
#include "core/per_game.h"

// Needed for Flat retrieval.
#include "render/r_data.h"


#include "render/r_sky.h"
#include "render/r_internal.h"

#include "core/doomdef.h"
#include "core/m_json.h"
#include "core/m_random.h"
#include "core/z_zone.h"
#include "render/r_renderer.h"
#include "render/r_state.h"
#include "sys/i_system.h"
#include "wad/w_wad.h"
#include "play/p_level.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace engine {


//
// sky mapping
//
int skytexturemid;


//
// R_InitSkyMap
// Called whenever the view size changes.
//
void R_InitSkyMap()
{
    // skyflatnum = R_FlatNumForName ( SKYFLATNAME );
    skytexturemid = 100 * FRACUNIT;
}

//
// ID24's SKYDEFS: each sky's height, scrolling and scale, a foreground
// drawn over some (type 2: its palette index 0 is see-through), fire
// skies (type 1, Legacy of Rust's SKYX4 and SKYX5: PSX Doom's fire, burning
// up the sky texture through the sky's own palette), and flats drawn as
// skies. They change only how things look: the fire uses the menu's
// random numbers, not the game's.
//
namespace {

struct SkyTexDef
{
    std::string name;
    int texture = -1;
    fixed_t mid = 100 * FRACUNIT;
    fixed_t scrollx = 0; // per tic: sky columns, units
    fixed_t scrolly = 0;
    fixed_t scalex = FRACUNIT; // texture columns (rows) per screen one
    fixed_t scaley = FRACUNIT;
    fixed_t currx = 0; // scrolled so far
    fixed_t curry = 0;
};

struct SkyDef
{
    int type = 0; // 0 normal, 1 fire, 2 with a foreground
    SkyTexDef background;
    SkyTexDef foreground;
    std::vector<byte> palette; // fire
    int updateTics = 2;
};

struct FlatMap
{
    std::string flat;
    std::string sky;
};

std::vector<SkyDef> g_skyDefs;
std::vector<FlatMap> g_flatMaps;

struct FireState
{
    int texture = -1;
    const SkyDef* def = nullptr;
    // Column by column (x * height + y), as the spread walks it and the
    // texture keeps its pixels: read in order, which the PSP's small cache
    // needs (row by row, each step was a row's width away).
    std::vector<byte> heat;
    int width = 0;
    int height = 0;
    int ticsLeft = 0;
};

FireState g_fire;

// The classic fire (PSX Doom's): each cell's heat spreads to the row
// above, a random 0-3 columns aside (the index arithmetic of the original
// row-by-row array kept: past a row's end it runs into the next row), one
// less half the time. Column by column, each from its second row down,
// one random number for each cell with heat, as the original.
// (Its sizes, the heat and the random place in locals: written through a
// byte pointer, they would be read again from memory at every cell.)
void updateFire()
{
    const int w = g_fire.width;
    const int h = g_fire.height;
    byte* const fire = g_fire.heat.data();
    {
        RandomStream::Run random(M_RandomStream());
        // A column whose spread can wrap (the first two, the last): the
        // place worked out in full.
        const auto edgeColumn = [&](int x) {
            byte* const column = fire + static_cast<std::size_t>(x) * h;
            for (int y = 1; y < h; ++y) {
                const byte heat = column[y];
                if (heat == 0) {
                    column[y - 1] = 0;
                    continue;
                }
                const int r = random.next() & 3;
                int tx = x - r + 1;
                int ty = y - 1;
                if (tx < 0) {
                    tx += w;
                    --ty;
                } else if (tx >= w) {
                    tx -= w;
                    ++ty;
                }
                if (ty >= 0)
                    fire[static_cast<std::size_t>(tx) * h + ty] = static_cast<byte>(heat - (r & 1));
            }
        };
        // The others never wrap (x - r + 1 stays within 0 to w - 1), nor
        // leave the top (y - 1 >= 0): the cell spread to is this one's
        // place plus (1 - r) columns and one row up, no multiply, no test.
        const std::ptrdiff_t toward[4] = {h - 1, -1, -h - 1,
                                          -2 * static_cast<std::ptrdiff_t>(h) - 1};
        const int inner = std::max(w - 3, 0); // columns 2 to w - 2
        for (int x = 0; x < w; ++x) {
            if (x < 2 || x >= 2 + inner) {
                edgeColumn(x);
                continue;
            }
            byte* cell = fire + static_cast<std::size_t>(x) * h + 1;
            byte* const end = cell + (h - 1);
            for (; cell < end; ++cell) {
                const byte heat = *cell;
                if (heat == 0) {
                    cell[-1] = 0;
                    continue;
                }
                const int r = random.next() & 3;
                cell[toward[r]] = static_cast<byte>(heat - (r & 1));
            }
        }
    }
    // Heat to colour by a table of every byte (the palette's last colour
    // past its end, as before), not a clamp at every pixel.
    byte colorOf[256];
    const std::vector<byte>& palette = g_fire.def->palette;
    for (std::size_t v = 0; v < 256; ++v)
        colorOf[v] = palette[std::min(v, palette.size() - 1)];
    byte* const pixels = R_TextureOwnPixels(g_fire.texture);
    const std::size_t cells = g_fire.heat.size();
    for (std::size_t i = 0; i < cells; ++i)
        pixels[i] = colorOf[fire[i]];
    R_TextureChanged(g_fire.texture);
}

SkyTexDef readSkyTex(const JsonValue& json)
{
    SkyTexDef out;
    out.name = json.stringOr("name");
    out.mid = static_cast<fixed_t>(json.numberOr("mid", 100) * FRACUNIT);
    out.scrollx = static_cast<fixed_t>(json.numberOr("scrollx", 0) / TICRATE * FRACUNIT);
    out.scrolly = static_cast<fixed_t>(json.numberOr("scrolly", 0) / TICRATE * FRACUNIT);
    const double sx = json.numberOr("scalex", 1);
    const double sy = json.numberOr("scaley", 1);
    out.scalex = sx != 0 ? static_cast<fixed_t>(FRACUNIT / sx) : FRACUNIT;
    out.scaley = sy != 0 ? static_cast<fixed_t>(FRACUNIT / sy) : FRACUNIT;
    return out;
}

const SkyDef* skyDefOf(int texture)
{
    for (const SkyDef& def : g_skyDefs)
        if (def.background.texture == texture)
            return &def;
    return nullptr;
}

SkyLayer layerOf(const SkyTexDef& t, int texture, bool masked)
{
    return {texture, t.mid, t.currx, t.curry, t.scalex, t.scaley, masked};
}

} // namespace

void R_LoadSkyDefs()
{
    g_skyDefs.clear();
    g_flatMaps.clear();
    g_fire = FireState{};
    const int lump = W_CheckNumForName("SKYDEFS");
    if (lump < 0)
        return;
    std::vector<char> text(static_cast<std::size_t>(W_LumpLength(lump)));
    W_ReadLump(lump, text.data());
    JsonValue root;
    std::string error;
    if (!M_ParseJson(text.data(), text.size(), root, error)) {
        I_Printf("SKYDEFS: %s\n", error.c_str());
        return;
    }
    const JsonValue& data = root["data"];
    for (const JsonValue& sky : data["skies"].array) {
        SkyDef def;
        def.type = static_cast<int>(sky.numberOr("type", 0));
        def.background = readSkyTex(sky);
        if (def.background.name.empty())
            continue;
        const JsonValue& fire = sky["fire"];
        if (def.type == 1 && fire.isObject()) {
            for (const JsonValue& entry : fire["palette"].array)
                if (entry.isNumber())
                    def.palette.push_back(static_cast<byte>(std::clamp(entry.number, 0.0, 255.0)));
            const double seconds = fire.numberOr("updatetime", 2.0 / TICRATE);
            def.updateTics = std::max(1, static_cast<int>(std::lround(seconds * TICRATE)));
            if (def.palette.empty())
                def.type = 0;
        }
        if (def.type == 2 && sky["foregroundtex"].isObject())
            def.foreground = readSkyTex(sky["foregroundtex"]);
        else if (def.type == 2)
            def.type = 0;
        g_skyDefs.push_back(std::move(def));
    }
    for (const JsonValue& map : data["flatmapping"].array)
        if (!map.stringOr("flat").empty() && !map.stringOr("sky").empty())
            g_flatMaps.push_back({map.stringOr("flat"), map.stringOr("sky")});
    I_Printf("SKYDEFS: %zu skies, %zu flats drawn as skies\n", g_skyDefs.size(), g_flatMaps.size());
}

void R_SkyLevelStarted()
{
    // (Texture numbers: patches can have changed them since start-up.)
    for (SkyDef& def : g_skyDefs) {
        def.background.texture = R_CheckTextureNumForName(def.background.name.c_str());
        def.foreground.texture =
            def.type == 2 ? R_CheckTextureNumForName(def.foreground.name.c_str()) : -1;
        def.background.currx = def.background.curry = 0;
        def.foreground.currx = def.foreground.curry = 0;
    }
    const int sky = R_Data().skytexture;
    if (sky == g_fire.texture)
        return; // still burning
    g_fire = FireState{};
    const SkyDef* def = skyDefOf(sky);
    if (!def || def->type != 1)
        return;
    g_fire.texture = sky;
    g_fire.def = def;
    g_fire.width = R_TextureWidth(sky);
    g_fire.height = R_TextureHeight(sky);
    g_fire.heat.assign(static_cast<std::size_t>(g_fire.width) * g_fire.height, 0);
    // The bottom row is the fire's source, at full heat; it starts already
    // burning.
    for (int x = 0; x < g_fire.width; ++x)
        g_fire.heat[(static_cast<std::size_t>(x) * g_fire.height) + g_fire.height - 1] =
            static_cast<byte>(def->palette.size() - 1);
    for (int i = 0; i < 64; ++i)
        updateFire();
    g_fire.ticsLeft = def->updateTics;
}

void R_SkyTicker()
{
    for (SkyDef& def : g_skyDefs) {
        def.background.currx += def.background.scrollx;
        def.background.curry += def.background.scrolly;
        def.foreground.currx += def.foreground.scrollx;
        def.foreground.curry += def.foreground.scrolly;
    }
    if (g_fire.texture < 0 || --g_fire.ticsLeft > 0)
        return;
    updateFire();
    g_fire.ticsLeft = g_fire.def->updateTics;
}

int R_SkyLayers(int texture, SkyLayer layers[2])
{
    const SkyDef* def = skyDefOf(texture);
    if (!def) {
        layers[0] = {texture, skytexturemid, 0, 0, FRACUNIT, FRACUNIT, false};
        return 1;
    }
    layers[0] = layerOf(def->background, texture, false);
    if (def->type != 2 || def->foreground.texture < 0)
        return 1;
    layers[1] = layerOf(def->foreground, def->foreground.texture, true);
    return 2;
}

void R_MapSkyFlats()
{
    for (const FlatMap& map : g_flatMaps) {
        const int flat = R_CheckFlatNumForName(map.flat.c_str());
        const int sky = R_CheckTextureNumForName(map.sky.c_str());
        if (flat < 0 || sky < 0)
            continue;
        for (sector_t& sector : P_Level().sectors) {
            if (sector.floorpic == flat) {
                sector.floorpic = static_cast<short>(R_Data().skyflatnum);
                sector.floorsky = static_cast<short>(sky);
            }
            if (sector.ceilingpic == flat) {
                sector.ceilingpic = static_cast<short>(R_Data().skyflatnum);
                sector.ceilingsky = static_cast<short>(sky);
            }
        }
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_flatMaps, g_fire, g_skyDefs, skytexturemid);

} // namespace engine
