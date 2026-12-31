// SPDX-License-Identifier: GPL-2.0-or-later
//
//
// A subsector's segs do not close its polygon (the BSP partition lines form
// the other edges), so each polygon is carved from a box around the map by
// the partition lines on the way down the tree, then by its segs.
//
#pragma once

#include "core/z_alloc.h"
#include "platform/Platform.h"
#include "render/hw/hw_common.h"

#include <array>
#include <cstdint>
#include <vector>

namespace engine::hw {

// Large polygons are split on this grid (and long walls into pieces this
// long) so per-vertex lighting can follow Doom's distance falloff.
constexpr float kLightGrid = 256.0f;
constexpr float kFineGrid = 64.0f;    // HW TEST: fine floors
constexpr float kCoarseGrid = 512.0f; // HW TEST: coarse floors
// A renderer that lights by distance itself: nothing cut (a grid wider
// than any map).
constexpr float kNoGrid = 1048576.0f;
extern float g_grid; // grid the level geometry was built with

// The grid HW TEST asks for now.
inline float lightGrid()
{
    if (const platform::Renderer3D* renderer = platform::renderer3d();
        renderer && renderer->lightsByDistance())
        return kNoGrid;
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

// A subsector's floor polygons ("pieces"): pieceCount of them, how many
// corners each has in g_pieceCorners from firstPiece, and their corners in
// g_points from firstPoint, one piece after another (forEachPiece).
// Its box: around its floor polygons and its segs (walls), with a unit to
// spare, in whole units rounded outward.
struct SubsectorGeometry
{
    int firstPoint = 0;
    int firstPiece = 0;
    int pieceCount = 0;
    std::int16_t minX = 0, minY = 0, maxX = 0, maxY = 0;
};

extern ZoneVector<Point> g_points;
extern ZoneVector<std::uint8_t> g_pieceCorners; // [piece]: its corners' count
extern ZoneVector<SubsectorGeometry> g_subsectorGeometry;

// f(corners, count) for each of a subsector's floor polygons, in order.
template <typename F>
void forEachPiece(const SubsectorGeometry& geometry, F&& f)
{
    const Point* corners = g_points.data() + geometry.firstPoint;
    const std::uint8_t* counts = g_pieceCorners.data() + geometry.firstPiece;
    for (int i = 0; i < geometry.pieceCount; ++i) {
        f(corners, static_cast<int>(counts[i]));
        corners += counts[i];
    }
}

// The corners along each seg, in order from v1 (its walls are split there
// to match): seg i's are g_segPoints from segPointsFirst(i) up to
// segPointsFirst(i + 1). Kept as a base every 256 segs and each seg's
// offset from it: two bytes a seg, not four.
constexpr int kSegBlockShift = 8;
extern ZoneVector<Point> g_segPoints;
extern ZoneVector<int> g_segPointBase;             // [seg >> kSegBlockShift]
extern ZoneVector<std::uint16_t> g_segPointOffset; // [seg], one more than the segs
inline int segPointsFirst(int seg)
{
    return g_segPointBase[static_cast<std::size_t>(seg >> kSegBlockShift)] +
           g_segPointOffset[static_cast<std::size_t>(seg)];
}

// The bounding boxes of the two sides of each node, as R_CheckBBox uses
// them, grown to hold the floor polygons below. The map's own boxes
// (node_t::bbox) only bound the segs. A subsector's polygon is also bounded
// by partition lines and can reach well outside the box of its segs, so
// culling with the map's boxes dropped floors that were in view: the sky
// showed through the floor near the player at some angles.
// In whole units rounded outward (BOXTOP etc.): two bytes a side, not four.
using NodeBox = std::array<std::int16_t, 4>;
extern ZoneVector<NodeBox> g_nodeBoxes; // [node * 2 + side]
// One in fixed point, as R_CheckBBox's.
inline std::array<fixed_t, 4> fixedBox(const NodeBox& box)
{
    return {box[0] * FRACUNIT, box[1] * FRACUNIT, box[2] * FRACUNIT, box[3] * FRACUNIT};
}

extern bool g_geometryValid;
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
