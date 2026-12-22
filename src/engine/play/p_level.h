// SPDX-License-Identifier: GPL-2.0-or-later
//
// The level's map data: vertexes, segs, sectors, subsectors, BSP nodes,
// linedefs and sidedefs, and the blockmap's origin.
//
// P_SetupLevel (p_setup.cpp) loads them and is the only code that replaces
// them; everything else reads them through P_Level(). The elements stay
// writable (doors, lifts and lights change sectors as the game runs), but
// which arrays make up the level, and their sizes, do not change outside
// the loader.
//
#pragma once

#include "core/doomdata.h"
#include "core/doomdef.h"
#include "core/m_fixed.h"
#include "render/r_defs.h"

namespace engine {

// One of the level's arrays and its size. Converts to a pointer to its
// first element, so indexing and pointer arithmetic work as they did on
// the plain arrays; also usable in range-for.
template <typename T>
class LevelArray
{
public:
    constexpr LevelArray() = default;
    constexpr LevelArray(T* data, int size) : data_(data), size_(size) {}

    constexpr int size() const { return size_; }
    constexpr T* begin() const { return data_; }
    constexpr T* end() const { return data_ + size_; }
    constexpr operator T*() const { return data_; }

private:
    T* data_ = nullptr;
    int size_ = 0;
};

struct Level
{
    LevelArray<vertex_t> vertexes;
    LevelArray<seg_t> segs;
    LevelArray<sector_t> sectors;
    LevelArray<subsector_t> subsectors;
    LevelArray<node_t> nodes;
    LevelArray<NodeBoxes> nodeBoxes; // (nodes'; NodeBoxes)
    LevelArray<line_t> lines;
    LevelArray<side_t> sides;
    LevelArray<SideNamesAt> sideNames; // (the sides that have any, in order)

    // Origin of the blockmap (map units, fixed point).
    fixed_t bmaporgx = 0;
    fixed_t bmaporgy = 0;
};

// What changes as the level is played: its timer, the totals the
// intermission compares the player's counts with, and the spawn spots the
// map's things gave. The playsim changes it through P_EditLevelState()
// (the loader clears it, spawning sets the totals and spots, the ticker
// advances the timer); so do G_DoReborn, which marks a start spot with the
// player it spawns there, and loading a saved game, which restores the
// timer.
constexpr int MAX_DM_STARTS = 10;

struct LevelState
{
    int leveltime = 0; // tics in game play, for par
    int totalkills = 0;
    int totalitems = 0;
    int totalsecret = 0;
    mapthing_t playerstarts[MAXPLAYERS] = {};
    mapthing_t deathmatchstarts[MAX_DM_STARTS] = {};
    mapthing_t* deathmatch_p = nullptr; // past the last deathmatch start
};

namespace level_internal {
// Owned by p_setup.cpp; read them through P_Level() and P_LevelState().
extern Level g_level;
extern LevelState g_levelState;
} // namespace level_internal

inline const Level& P_Level()
{
    return level_internal::g_level;
}

// What side `side`'s texture names are besides textures (all -1: none).
inline const SideNames& P_SideNames(int side)
{
    static const SideNames kNone;
    const auto& kept = P_Level().sideNames;
    int lo = 0, hi = kept.size();
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (kept[mid].side < side)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < kept.size() && kept[lo].side == side ? kept[lo].names : kNone;
}

// Node `node`'s child `side`'s box in fixed point (BOXTOP, BOXBOTTOM,
// BOXLEFT, BOXRIGHT).
inline void P_NodeBox(int node, int side, fixed_t box[4])
{
    const short* const b = P_Level().nodeBoxes[node].bbox[side];
    for (int k = 0; k < 4; ++k)
        box[k] = b[k] * FRACUNIT;
}

inline const LevelState& P_LevelState()
{
    return level_internal::g_levelState;
}

inline LevelState& P_EditLevelState()
{
    return level_internal::g_levelState;
}

} // namespace engine
