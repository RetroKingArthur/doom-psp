// SPDX-License-Identifier: GPL-2.0-or-later
//
//
// A subsector's segs do not close its polygon (the BSP partition lines form
// the other edges), so each polygon is carved from a box around the map by
// the partition lines on the way down the tree, then by its segs.
//
#pragma once

#include "core/z_alloc.h"
#include "render/hw/hw_common.h"

#include <array>
#include <vector>

namespace engine::hw {

// Large polygons are split on this grid (and long walls into pieces this
// long) so per-vertex lighting can follow Doom's distance falloff.
constexpr float kLightGrid = 256.0f;
constexpr float kFineGrid = 64.0f;    // HW TEST: fine floors
constexpr float kCoarseGrid = 512.0f; // HW TEST: coarse floors
extern float g_grid;                  // grid the level geometry was built with

// The grid HW TEST asks for now.
inline float lightGrid()
{
    switch (hwTest()) {
    case HwTest::FineFloors:
        return kFineGrid;
    case HwTest::CoarseFloors:
        return kCoarseGrid;
    default:
        return kLightGrid;
    }
}

constexpr int kMaxPolygonVertices = 48;

struct Point
{
    float x, y;
};

struct Piece
{
    int first;
    int count;
};

struct SubsectorGeometry
{
    int firstPiece = 0;
    int pieceCount = 0;
    // Around its floor polygons and its segs (walls), with a unit to spare.
    float minX = 0, minY = 0, maxX = 0, maxY = 0;
};

extern ZoneVector<Point> g_points;
extern ZoneVector<Piece> g_pieces;
extern ZoneVector<SubsectorGeometry> g_subsectorGeometry;
extern ZoneVector<Point> g_segPoints;   // corners along each seg, in order from v1
extern ZoneVector<int> g_segPointFirst; // [seg] .. [seg + 1] in g_segPoints

// The bounding boxes of the two sides of each node, as R_CheckBBox uses
// them, grown to hold the floor polygons below. The map's own boxes
// (node_t::bbox) only bound the segs. A subsector's polygon is also bounded
// by partition lines and can reach well outside the box of its segs, so
// culling with the map's boxes dropped floors that were in view: the sky
// showed through the floor near the player at some angles.
using NodeBox = std::array<fixed_t, 4>;
extern ZoneVector<NodeBox> g_nodeBoxes; // [node * 2 + side]

extern bool g_geometryValid;
extern unsigned g_geometryBuilds; // counts the builds (what is kept of one is the build's)
// The level's geometry did not fit in memory (a big map on a 24 MB PSP):
// the level is drawn in software.
extern bool g_geometryTooBig;

// Where the level's preparation went (the log's breakdown), in ms.
struct PrepareTimes
{
    int polygons = 0;
    int edges = 0;
    int boxes = 0;
};
extern PrepareTimes g_prepareTimes;

// Builds the level's geometry, or reads it from the cache; gives up on it,
// freeing what it took, when it does not fit in memory.
void buildGeometry();
// Frees it (before the next level is loaded: it may be in the zone).
void releaseGeometry();

} // namespace engine::hw
