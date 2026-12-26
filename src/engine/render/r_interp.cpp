// SPDX-License-Identifier: GPL-2.0-or-later
//
// Frame interpolation: frames drawn between tics. See r_interp.h.
//
#include "render/r_interp.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "core/doomstat.h"
#include "game/g_session.h"
#include "game/m_settings.h"
#include "play/d_player.h"
#include "play/p_level.h"
#include "play/p_mobj.h"
#include "play/p_play.h"
#include "play/p_scroll.h"
#include "ui/am_map.h"
#include "play/p_rules.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace engine {

namespace {

// Further than this in a tic (map units, any way) is a jump, drawn where
// it lands: a thing moves at most 30 a tic each way (MAXMOVE), the fastest
// doors and lifts 8 or so; teleports and instant floors go further.
constexpr fixed_t kJump = 64 * FRACUNIT;

// What R_InterpStoreTic kept, as the last tic began.
unsigned g_tic = 0;    // which tic that was (a count; things' drawtic)
bool g_stored = false; // kept, and for the level being played
int g_storedLeveltime = 0;
unsigned g_levelLoads = 0;
unsigned g_storedLevelLoads = 0;

struct PlayerFrom
{
    const mobj_t* mo = nullptr; // (another, or none: it was born again)
    fixed_t viewz = 0;
    bool shown[NUMPSPRITES] = {};
    fixed_t sx[NUMPSPRITES] = {};
    fixed_t sy[NUMPSPRITES] = {};
};
PlayerFrom g_players[MAXPLAYERS];

// Each sector's floor then ceiling height.
std::vector<fixed_t> g_sectorFrom;

// Scrolled walls' and flats' texture offsets.
struct OffsetFrom
{
    fixed_t* where;
    fixed_t from;
};
std::vector<OffsetFrom> g_offsetFrom;
// The level's walls scrolled by the original games' special (48: not a
// scroller thinker but P_UpdateSpecials, on maps not played by Boom's
// rules).
std::vector<int> g_scrolledSides;

// This frame: drawn part way (and how far), and the heights and offsets
// it put in place, with the real ones they stand for.
bool g_active = false;
fixed_t g_fraction = FRACUNIT;
struct Swap
{
    fixed_t* where;
    fixed_t real;
    fixed_t drawn;
};
std::vector<Swap> g_swaps;
bool g_swapped = false;

// (In unsigned arithmetic: a scrolled offset wraps around.)
fixed_t difference(fixed_t from, fixed_t to)
{
    return static_cast<fixed_t>(static_cast<std::uint32_t>(to) - static_cast<std::uint32_t>(from));
}

fixed_t lerp(fixed_t from, fixed_t to)
{
    return static_cast<fixed_t>(
        static_cast<std::uint32_t>(from) +
        static_cast<std::uint32_t>(FixedMul(difference(from, to), g_fraction)));
}

angle_t lerpAngle(angle_t from, angle_t to)
{
    // The short way round.
    return from + static_cast<angle_t>(FixedMul(static_cast<fixed_t>(to - from), g_fraction));
}

bool jumped(fixed_t from, fixed_t to)
{
    const fixed_t d = difference(from, to);
    return d > kJump || d < -kJump;
}

// Whether the level's last tic moved it, and what was kept as it began is
// still the level's.
bool moving()
{
    return g_stored && G_Session().gamestate == GS_LEVEL && g_storedLevelLoads == g_levelLoads &&
           P_LevelState().leveltime == g_storedLeveltime + 1 &&
           g_sectorFrom.size() == 2 * static_cast<std::size_t>(P_Level().sectors.size());
}

// Whether a thing is drawn part way: kept as the tic began, not jumped.
bool follows(const mobj_t* mo)
{
    return g_active && mo->drawtic == g_tic && !jumped(mo->drawfromx, mo->x) &&
           !jumped(mo->drawfromy, mo->y) && !jumped(mo->drawfromz, mo->z);
}

void putDrawn()
{
    for (Swap& s : g_swaps) {
        s.real = *s.where;
        *s.where = s.drawn;
    }
    g_swapped = true;
}

void putReal()
{
    for (const Swap& s : g_swaps)
        *s.where = s.real;
    g_swapped = false;
}

void addSwap(fixed_t* where, fixed_t from, bool jumps)
{
    const fixed_t real = *where;
    if (real == from || (jumps && jumped(from, real)))
        return;
    g_swaps.push_back({where, real, lerp(from, real)});
}

} // namespace

void R_InterpLevelLoaded()
{
    ++g_levelLoads;
    g_stored = false;
    g_scrolledSides.clear();
    if (P_Rules().boom)
        return; // (Boom's scrollers move its walls: thinkers)
    for (const line_t& line : P_Level().lines)
        if (line.special == 48 && line.sidenum[0] >= 0)
            g_scrolledSides.push_back(line.sidenum[0]);
}

void R_InterpStoreTic()
{
    g_stored = false;
    // (No level loaded yet: the game starts in GS_LEVEL.)
    if (!M_Settings().video_interpolate || G_Session().gamestate != GS_LEVEL || !g_levelLoads)
        return;
    if (++g_tic == 0)
        g_tic = 1; // (0: never kept)

    // The things where they are, and the scrollers' offsets, in one pass
    // over the thinkers (it was two: some 2,400 on Legacy of Rust MAP13).
    g_offsetFrom.clear();
    auto keep = [](fixed_t& offset) { g_offsetFrom.push_back({&offset, offset}); };
    for (thinker_t* th : P_Thinkers()) {
        if (th->thinksAs<mobj_t>()) {
            auto* mo = reinterpret_cast<mobj_t*>(th);
            mo->drawfromx = mo->x;
            mo->drawfromy = mo->y;
            mo->drawfromz = mo->z;
            mo->drawfromangle = mo->angle;
            mo->drawtic = g_tic;
            continue;
        }
        if (!th->thinksAs<scroll_t>())
            continue;
        const auto* s = reinterpret_cast<const scroll_t*>(th);
        if (s->type == sc_side) {
            side_t& side = P_Level().sides[s->affectee];
            keep(side.textureoffset);
            keep(side.rowoffset);
        } else if (s->type == sc_floor) {
            keep(P_Level().sectors[s->affectee].floor_xoffs);
            keep(P_Level().sectors[s->affectee].floor_yoffs);
        } else if (s->type == sc_ceiling) {
            keep(P_Level().sectors[s->affectee].ceiling_xoffs);
            keep(P_Level().sectors[s->affectee].ceiling_yoffs);
        }
    }
    for (int i = 0; i < MAXPLAYERS; ++i) {
        const player_t& player = players[i];
        PlayerFrom& from = g_players[i];
        from.mo = G_Session().playeringame[i] ? player.mo : nullptr;
        from.viewz = player.viewz;
        for (int p = 0; p < NUMPSPRITES; ++p) {
            from.shown[p] = player.psprites[p].state != nullptr;
            from.sx[p] = player.psprites[p].sx;
            from.sy[p] = player.psprites[p].sy;
        }
    }

    const auto& sectors = P_Level().sectors;
    g_sectorFrom.resize(2 * static_cast<std::size_t>(sectors.size()));
    for (int i = 0; i < sectors.size(); ++i) {
        g_sectorFrom[2 * static_cast<std::size_t>(i)] = sectors[i].floorheight;
        g_sectorFrom[2 * static_cast<std::size_t>(i) + 1] = sectors[i].ceilingheight;
    }

    for (const int side : g_scrolledSides)
        keep(P_Level().sides[side].textureoffset);
    // Once each (several scrollers can move one wall).
    std::sort(g_offsetFrom.begin(), g_offsetFrom.end(),
              [](const OffsetFrom& a, const OffsetFrom& b) { return a.where < b.where; });
    g_offsetFrom.erase(
        std::unique(g_offsetFrom.begin(), g_offsetFrom.end(),
                    [](const OffsetFrom& a, const OffsetFrom& b) { return a.where == b.where; }),
        g_offsetFrom.end());

    g_storedLeveltime = P_LevelState().leveltime;
    g_storedLevelLoads = g_levelLoads;
    g_stored = true;
}

bool R_InterpBetweenTics()
{
    return M_Settings().video_interpolate && moving() && !AM_Active();
}

void R_InterpBeginFrame(fixed_t fraction)
{
    if (g_swapped)
        putReal();
    g_swaps.clear();
    g_active = false;
    if (!M_Settings().video_interpolate || fraction >= FRACUNIT || !moving())
        return;
    g_fraction = std::max(fraction, 0);
    g_active = true;

    const auto& sectors = P_Level().sectors;
    for (int i = 0; i < sectors.size(); ++i) {
        addSwap(&sectors[i].floorheight, g_sectorFrom[2 * static_cast<std::size_t>(i)], true);
        addSwap(&sectors[i].ceilingheight, g_sectorFrom[2 * static_cast<std::size_t>(i) + 1], true);
    }
    // (Offsets go round: never a jump.)
    for (const OffsetFrom& offset : g_offsetFrom)
        addSwap(offset.where, offset.from, false);
    putDrawn();
}

void R_InterpEndFrame()
{
    if (g_swapped)
        putReal();
    g_active = false;
}

InterpPause::InterpPause() : paused_(g_swapped)
{
    if (paused_)
        putReal();
}

InterpPause::~InterpPause()
{
    if (paused_)
        putDrawn();
}

InterpPlace R_InterpThing(const mobj_t* thing)
{
    if (!follows(thing))
        return {thing->x, thing->y, thing->z, thing->angle};
    return {lerp(thing->drawfromx, thing->x), lerp(thing->drawfromy, thing->y),
            lerp(thing->drawfromz, thing->z), lerpAngle(thing->drawfromangle, thing->angle)};
}

namespace {
// The view predicted this frame (no player: none).
struct Predicted
{
    const player_t* player = nullptr;
    InterpPlace before{}, after{};
} g_predicted;
} // namespace

void R_InterpPredict(const player_t* player, const InterpPlace& before, const InterpPlace& after)
{
    g_predicted = {player, before, after};
}

void R_InterpPredictEnd()
{
    g_predicted = {};
}

bool R_InterpHidden(const mobj_t* thing)
{
    return g_predicted.player && g_predicted.player->mo == thing;
}

InterpPlace R_InterpView(const player_t* player)
{
    if (g_predicted.player == player) {
        const InterpPlace& from = g_predicted.before;
        const InterpPlace& to = g_predicted.after;
        if (!g_active || jumped(from.x, to.x) || jumped(from.y, to.y) || jumped(from.z, to.z))
            return to;
        return {lerp(from.x, to.x), lerp(from.y, to.y), lerp(from.z, to.z),
                lerpAngle(from.angle, to.angle)};
    }
    const mobj_t* mo = player->mo;
    const PlayerFrom& from = g_players[player - players];
    if (!follows(mo) || from.mo != mo || jumped(from.viewz, player->viewz))
        return {mo->x, mo->y, player->viewz, mo->angle};
    return {lerp(mo->drawfromx, mo->x), lerp(mo->drawfromy, mo->y), lerp(from.viewz, player->viewz),
            lerpAngle(mo->drawfromangle, mo->angle)};
}

void R_InterpPSprite(const player_t* player, int which, fixed_t& sx, fixed_t& sy)
{
    if (!g_active)
        return;
    const PlayerFrom& from = g_players[player - players];
    if (from.mo != player->mo || !from.shown[which] || jumped(from.sx[which], sx) ||
        jumped(from.sy[which], sy))
        return;
    sx = lerp(from.sx[which], sx);
    sy = lerp(from.sy[which], sy);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_predicted, g_fraction, g_levelLoads, g_offsetFrom, g_sectorFrom, g_scrolledSides,
         g_storedLeveltime, g_storedLevelLoads, g_tic, g_swaps, g_active, g_stored, g_players,
         g_swapped);

} // namespace engine
