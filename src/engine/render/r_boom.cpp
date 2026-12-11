// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's view effects, shared by the software and hardware renderers:
// deep water and other fake floors (line special 242), floor and ceiling
// lighting from another sector (213, 261), and the translucency table
// for see-through middle textures (260). As in Boom 2.02 and PrBoom+.
//
#include "render/r_boom.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "core/z_zone.h"
#include "play/p_play.h"
#include "render/r_local.h"
#include "render/r_state.h"
#include "wad/w_wad.h"

#include <cstdlib>
#include <vector>

namespace engine {

namespace {

std::vector<byte> g_main; // the standard translucency table

int lightOf(int lightsec, int own)
{
    return lightsec == -1 ? own : P_Level().sectors[lightsec].lightlevel;
}

// The light a control sector gives the planes it draws.
void controlLights(const sector_t* s, int* floorlight, int* ceilinglight)
{
    if (floorlight)
        *floorlight = lightOf(s->floorlightsec, s->lightlevel);
    if (ceilinglight)
        *ceilinglight = lightOf(s->ceilinglightsec, s->lightlevel);
}

} // namespace

sector_t* R_FakeFlat(sector_t* sec, sector_t* temp, int* floorlight, int* ceilinglight, bool back)
{
    if (floorlight)
        *floorlight = lightOf(sec->floorlightsec, sec->lightlevel);
    if (ceilinglight)
        *ceilinglight = lightOf(sec->ceilinglightsec, sec->lightlevel);

    if (sec->heightsec == -1)
        return sec;

    // Drawn with the control sector's heights: where the view is decides
    // which of its three spaces (under the fake floor, between, above the
    // fake ceiling) is seen.
    const sector_t* s = &P_Level().sectors[sec->heightsec];
    const fixed_t viewz = R_View().view.z;
    const player_t* viewer = R_View().view.player;
    const int viewsec = viewer && viewer->mo ? viewer->mo->subsector->sector->heightsec : -1;
    const bool underwater = viewsec != -1 && viewz <= P_Level().sectors[viewsec].floorheight;

    *temp = *sec;
    temp->floorheight = s->floorheight;
    temp->ceilingheight = s->ceilingheight;

    if (underwater) {
        // Below the fake floor: the real floor, up to the fake one.
        temp->floorheight = sec->floorheight;
        temp->ceilingheight = s->floorheight - 1;
        if (!back) {
            temp->floorpic = s->floorpic;
            temp->floor_xoffs = s->floor_xoffs;
            temp->floor_yoffs = s->floor_yoffs;
            temp->floor_rotation = s->floor_rotation;
            if (s->ceilingpic == R_Data().skyflatnum) {
                temp->floorheight = temp->ceilingheight + 1;
                temp->ceilingpic = temp->floorpic;
                temp->ceiling_xoffs = temp->floor_xoffs;
                temp->ceiling_yoffs = temp->floor_yoffs;
                temp->ceiling_rotation = temp->floor_rotation;
            } else {
                temp->ceilingpic = s->ceilingpic;
                temp->ceiling_xoffs = s->ceiling_xoffs;
                temp->ceiling_yoffs = s->ceiling_yoffs;
                temp->ceiling_rotation = s->ceiling_rotation;
            }
            temp->lightlevel = s->lightlevel;
            controlLights(s, floorlight, ceilinglight);
        }
    } else if (viewsec != -1 && viewz >= P_Level().sectors[viewsec].ceilingheight &&
               sec->ceilingheight > s->ceilingheight) {
        // Above the fake ceiling: from it to the real ceiling.
        temp->ceilingheight = s->ceilingheight;
        temp->floorheight = s->ceilingheight + 1;
        temp->floorpic = temp->ceilingpic = s->ceilingpic;
        temp->floor_xoffs = temp->ceiling_xoffs = s->ceiling_xoffs;
        temp->floor_yoffs = temp->ceiling_yoffs = s->ceiling_yoffs;
        temp->floor_rotation = temp->ceiling_rotation = s->ceiling_rotation;
        if (s->floorpic != R_Data().skyflatnum) {
            temp->ceilingheight = sec->ceilingheight;
            temp->floorpic = s->floorpic;
            temp->floor_xoffs = s->floor_xoffs;
            temp->floor_yoffs = s->floor_yoffs;
            temp->floor_rotation = s->floor_rotation;
        }
        temp->lightlevel = s->lightlevel;
        controlLights(s, floorlight, ceilinglight);
    }
    return temp;
}

const byte* R_TranMap(int lump)
{
    // A WAD's own table (a line can name one), else the one Boom builds
    // from the palette: two-thirds the texture, a third what is behind.
    if (lump >= 0 && W_LumpLength(lump) >= 256 * 256)
        return W_CacheLumpNumAs<byte>(lump, PU_CACHE);

    if (!g_main.empty())
        return g_main.data();
    if (const int own = W_CheckNumForName("TRANMAP"); own >= 0 && W_LumpLength(own) >= 256 * 256) {
        const byte* data = W_CacheLumpNumAs<byte>(own, PU_CACHE);
        g_main.assign(data, data + 256 * 256);
        return g_main.data();
    }

    constexpr int kPercent = 66; // of the texture
    const byte* palette = W_CacheLumpNameAs<byte>("PLAYPAL", PU_CACHE);
    // Nearest palette colour of an RGB at 5 bits a channel, filled in as
    // the table asks for it (a few thousand of the 32768).
    std::vector<short> nearest(32 * 32 * 32, -1);
    auto closest = [&](int r, int g, int b) {
        const int key = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
        short& found = nearest[static_cast<std::size_t>(key)];
        if (found < 0) {
            int best = 0;
            int bestDistance = 1 << 30;
            for (int i = 0; i < 256; ++i) {
                const int dr = palette[i * 3] - r;
                const int dg = palette[i * 3 + 1] - g;
                const int db = palette[i * 3 + 2] - b;
                const int d = dr * dr + dg * dg + db * db;
                if (d < bestDistance) {
                    bestDistance = d;
                    best = i;
                }
            }
            found = static_cast<short>(best);
        }
        return static_cast<byte>(found);
    };
    g_main.resize(256 * 256);
    // [behind * 256 + texture]
    for (int behind = 0; behind < 256; ++behind) {
        for (int tex = 0; tex < 256; ++tex) {
            auto mix = [&](int c) {
                return (palette[tex * 3 + c] * kPercent +
                        palette[behind * 3 + c] * (100 - kPercent)) /
                       100;
            };
            g_main[static_cast<std::size_t>(behind) * 256 + static_cast<std::size_t>(tex)] =
                closest(mix(0), mix(1), mix(2));
        }
    }
    return g_main.data();
}

void R_ForgetTranMap()
{
    g_main.clear();
}

SkyTransfer R_SkyTransfer(int line)
{
    const line_t& l = P_Level().lines[line];
    const side_t& side = P_Level().sides[l.sidenum[0]];
    // (Doom draws its sky mirrored: 271 undoes that, 272 keeps it.)
    return {R_Data().texturetranslation[side.toptexture], side.textureoffset, side.rowoffset,
            l.special != 272};
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_main);

} // namespace engine
