// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/m_memory.h"
#include "render/hw/hw_geometry.h"
#include "core/per_game.h"

#include "render/hw/hw_geocache.h"
#include "render/hw/hw_scene.h"
#include "core/m_argv.h"
#include "core/m_bbox.h"
#include "game/d_cache.h"
#include "play/p_play.h"
#include "render/r_local.h"
#include "sys/i_busy.h"
#include "sys/i_system.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <deque>
#include <new>
#include <utility>
#include <cstdint>
#include <vector>
#include <tuple>

namespace engine::hw {

float g_grid = kLightGrid;
ZoneVector<Point> g_points;
ZoneVector<std::uint8_t> g_pieceCorners;
ZoneVector<SubsectorGeometry> g_subsectorGeometry;
ZoneVector<Point> g_segPoints;
ZoneVector<int> g_segPointBase;
ZoneVector<std::uint16_t> g_segPointOffset;
ZoneVector<NodeBox> g_nodeBoxes;
bool g_geometryValid = false;
bool g_geometryTooBig = false;
PrepareTimes g_prepareTimes;

namespace {

// While it is built, each floor polygon's first corner too (shareEdges
// moves them); packPieces keeps only the counts.
struct Piece
{
    int first;
    int count;
};
ZoneVector<Piece> g_pieces;

struct DPoint
{
    double x, y;
    float fx = 0, fy = 0; // the same in floats (polygon corners): for quick tests
};
using DPolygon = std::vector<DPoint>;

DPoint corner(double x, double y)
{
    return {x, y, static_cast<float>(x), static_cast<float>(y)};
}

// Whether two corners are one (within a hundredth of a unit both ways).
// The floats rule most pairs out at once (each is within 1/128 of a unit
// of its double, below 65536).
bool sameCorner(const DPoint& p, const DPoint& q)
{
    if (std::fabs(p.fx - q.fx) > 0.05f || std::fabs(p.fy - q.fy) > 0.05f)
        return false;
    return std::fabs(p.x - q.x) < 0.01 && std::fabs(p.y - q.y) < 0.01;
}

// Clips `in` by the line through o along d: `front` gets the part on side
// 0, Doom's front side (R_PointOnSide() == 0, the right of d), `back` the
// part on side 1; either may be null. A corner within a hundredth of a
// unit of the line is on both sides.
//
// The sums are in doubles (floats cannot tell a hundredth of a unit apart
// that far from the origin), and the PSP's FPU has none: each operation
// is a library call. So the work is kept to what decides the result:
// - each corner's side is first told in floats, which settles it unless
//   it is too close to call (the floats' error bound, 16 times over);
// - its exact distance (and the line's length, a square root) only for
//   those, and for both ends of an edge crossing the line;
// - one pass for both sides: their distances are each other's negations,
//   so an edge's crossing point is the same (IEEE negation and division
//   are exact), worked out once;
// - repeated corners are looked for only next to a crossing point: an
//   input's neighbouring corners are already apart (every polygon here is
//   a clip's output, or the level's bounding box);
// - nothing is allocated (the scratch buffers keep their room).
// The result is the same, bit for bit, as working everything out exactly.
void clipPolygon(const DPolygon& in, DPoint o, DPoint d, DPolygon* front, DPolygon* back)
{
    if (front)
        front->clear();
    if (back)
        back->clear();
    // (d's coordinates are differences of fixed-point values: their squares
    // cannot underflow, so a zero length is both being zero.)
    if (d.x == 0 && d.y == 0) {
        if (front)
            *front = in;
        if (back)
            *back = in;
        return;
    }
    constexpr double kEpsilon = 0.01; // map units
    const std::size_t n = in.size();
    static std::vector<double> distance;   // side 1's (side 0's is its negation)
    static std::vector<char> exact;        // distance[i] worked out
    static std::vector<signed char> in0;   // on side 0
    static std::vector<signed char> in1;   // on side 1
    static std::vector<char> crossingDone; // crossing[i]: on edge i -> i + 1
    static std::vector<DPoint> crossing;
    PER_GAME(distance, exact, in0, in1, crossingDone, crossing);
    distance.resize(n);
    exact.assign(n, 0);
    in0.resize(n);
    in1.resize(n);
    crossingDone.assign(n, 0);
    crossing.resize(n);
    double length = 0;
    auto exactDistance = [&](std::size_t i) {
        if (!exact[i]) {
            if (length == 0) {
                // Along an axis, the square root of the square is the
                // length itself, exactly (IEEE's are correctly rounded).
                if (d.y == 0)
                    length = std::fabs(d.x);
                else if (d.x == 0)
                    length = std::fabs(d.y);
                else
                    length = std::sqrt(d.x * d.x + d.y * d.y);
            }
            const DPoint& p = in[i];
            distance[i] = ((p.y - o.y) * d.x - (p.x - o.x) * d.y) / length;
            exact[i] = 1;
        }
        return distance[i];
    };

    const auto ox = static_cast<float>(o.x);
    const auto oy = static_cast<float>(o.y);
    const auto dx = static_cast<float>(d.x);
    const auto dy = static_cast<float>(d.y);
    const float flength = std::sqrt(dx * dx + dy * dy);
    const float adx = std::fabs(dx);
    const float ady = std::fabs(dy);
    const auto threshold = static_cast<float>(kEpsilon);
    for (std::size_t i = 0; i < n; ++i) {
        const DPoint& p = in[i];
        const float ex = p.fx - ox;
        const float ey = p.fy - oy;
        const float v = (ey * dx - ex * dy) / flength;
        // How far off the float can be, 16 times over: each coordinate's
        // rounding to float and the subtraction (2^-23 of their size), then
        // each product's, the difference's, the division's and the length's
        // (2^-22 of theirs, and of the result).
        const float errX = (std::fabs(p.fx) + std::fabs(ox)) * (1.0f / 8388608);
        const float errY = (std::fabs(p.fy) + std::fabs(oy)) * (1.0f / 8388608);
        const float bound =
            16.0f * ((errY * adx + errX * ady +
                      (std::fabs(ey) * adx + std::fabs(ex) * ady) * (1.0f / 4194304)) /
                         flength +
                     std::fabs(v) * (1.0f / 4194304));
        // side 1: v >= -epsilon; side 0: -v >= -epsilon.
        if (back) {
            if (v >= -threshold + bound)
                in1[i] = 1;
            else if (v < -threshold - bound)
                in1[i] = 0;
            else
                in1[i] = exactDistance(i) >= -kEpsilon ? 1 : 0;
        }
        if (front) {
            if (v <= threshold - bound)
                in0[i] = 1;
            else if (v > threshold + bound)
                in0[i] = 0;
            else
                in0[i] = -exactDistance(i) >= -kEpsilon ? 1 : 0;
        }
    }

    for (int s = 0; s < 2; ++s) {
        DPolygon* out = s == 0 ? front : back;
        if (!out)
            continue;
        const std::vector<signed char>& inside = s == 0 ? in0 : in1;
        long lastInput = -2; // the input corner last kept (-1: a crossing)
        auto keep = [&](const DPoint& p, long input) {
            const bool neighbour = input >= 0 && lastInput == input - 1;
            if (!neighbour && !out->empty() && sameCorner(p, out->back()))
                return;
            out->push_back(p);
            lastInput = input;
        };
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t next = i + 1 == n ? 0 : i + 1;
            if (inside[i])
                keep(in[i], static_cast<long>(i));
            if (inside[i] != inside[next]) {
                const double va = exactDistance(i);
                const double vb = exactDistance(next);
                if (va != vb) {
                    if (!crossingDone[i]) {
                        const DPoint& a = in[i];
                        const DPoint& b = in[next];
                        const double t = std::clamp(va / (va - vb), 0.0, 1.0);
                        crossing[i] = corner(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
                        crossingDone[i] = 1;
                    }
                    keep(crossing[i], -1);
                }
            }
        }
        while (out->size() > 1 && sameCorner(out->front(), out->back()))
            out->pop_back();
    }
}

void storePiece(const DPolygon& polygon)
{
    if (polygon.size() < 3)
        return;
    // (More corners than a polygon may have: a convex polygon's fan, in
    // pieces that share its first corner. Only uncut floors are so big:
    // lightsByDistance.)
    const int count = static_cast<int>(polygon.size());
    for (int first = 1; first + 1 < count; first += kMaxPolygonVertices - 2) {
        const int last = std::min(first + kMaxPolygonVertices - 2, count - 1);
        g_pieces.push_back({static_cast<int>(g_points.size()), last - first + 2});
        g_points.push_back({polygon[0].fx, polygon[0].fy});
        for (int i = first; i <= last; ++i)
            g_points.push_back(
                {polygon[static_cast<std::size_t>(i)].fx, polygon[static_cast<std::size_t>(i)].fy});
    }
}

// Splits along the light grid on one axis, then hands the parts on.
void splitOnGrid(const DPolygon& polygon, bool alongX)
{
    double lo = 1e30;
    double hi = -1e30;
    for (const DPoint& p : polygon) {
        const double v = alongX ? p.x : p.y;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    // (Scratch per axis: the split along x hands its parts to the one along
    // y, which hands them on to storePiece.)
    static DPolygon scratch[2][3];
    PER_GAME(scratch);
    DPolygon& rest = scratch[alongX][0];
    DPolygon& part = scratch[alongX][1];
    DPolygon& remainder = scratch[alongX][2];
    rest = polygon;
    const double grid = g_grid;
    const auto first = static_cast<long>(std::floor(lo / grid)) + 1;
    for (long k = first; k * grid < hi - 0.5; ++k) {
        const double line = static_cast<double>(k) * grid;
        // Line along the other axis; side 1 (left of d) is the lower part.
        const DPoint o = alongX ? DPoint{line, 0} : DPoint{0, line};
        const DPoint d = alongX ? DPoint{0, 1} : DPoint{-1, 0};
        clipPolygon(rest, o, d, &remainder, &part);
        if (part.size() >= 3) {
            if (alongX)
                splitOnGrid(part, false);
            else
                storePiece(part);
        }
        rest.swap(remainder);
        if (rest.size() < 3)
            return;
    }
    if (alongX)
        splitOnGrid(rest, false);
    else
        storePiece(rest);
}

void buildSubsector(int num, const DPolygon& bspPolygon)
{
    I_BusyTick(); // (a big level takes seconds: the wheel turns)
    const subsector_t& sub = P_Level().subsectors[num];
    static DPolygon polygon;
    static DPolygon clipped;
    PER_GAME(polygon, clipped);
    polygon = bspPolygon;
    for (int i = 0; i < sub.numlines; ++i) {
        const seg_t& seg = P_Level().segs[sub.firstline + i];
        // Only walls onto nothing (one-sided): beyond a two-sided one lies
        // another subsector, whose piece the same partition lines bound.
        // Its seg, a node builder's rounded points, misses them by up to a
        // unit or two: cut by it, the two pieces' borders differed, a thin
        // wedge neither covered (the sky seen through it, a line of dots).
        if (seg.backsector)
            continue;
        const DPoint o{toFloat(seg.v1->x), toFloat(seg.v1->y)};
        const DPoint d{toFloat(seg.v2->x) - o.x, toFloat(seg.v2->y) - o.y};
        clipPolygon(polygon, o, d, &clipped, nullptr);
        if (clipped.size() < 3)
            break; // degenerate: keep what the BSP gave
        polygon.swap(clipped);
    }
    SubsectorGeometry& geometry = g_subsectorGeometry[num];
    geometry.firstPiece = static_cast<int>(g_pieces.size());
    splitOnGrid(polygon, true);
    geometry.pieceCount = static_cast<int>(g_pieces.size()) - geometry.firstPiece;
}

// Each depth of the tree its own two polygon buffers, kept from node to node
// (a deque: buffers already handed down stay where they are).
std::deque<DPolygon> g_nodePolygons;

void buildNode(int num, const DPolygon& polygon, std::size_t depth = 0)
{
    if (num & NF_SUBSECTOR) {
        buildSubsector(num == -1 ? 0 : num & ~NF_SUBSECTOR, polygon);
        return;
    }
    const node_t& node = P_Level().nodes[num];
    const DPoint o{toFloat(node.x), toFloat(node.y)};
    const DPoint d{toFloat(node.dx), toFloat(node.dy)};
    while (g_nodePolygons.size() <= 2 * depth + 1)
        g_nodePolygons.emplace_back();
    DPolygon* sides[2] = {&g_nodePolygons[2 * depth], &g_nodePolygons[2 * depth + 1]};
    clipPolygon(polygon, o, d, sides[0], sides[1]);
    for (int s = 0; s < 2; ++s) {
        if (sides[s]->size() >= 3)
            buildNode(node.children[s], *sides[s], depth + 1);
        else if (node.children[s] & NF_SUBSECTOR)
            buildSubsector(node.children[s] & ~NF_SUBSECTOR, polygon);
    }
}

// Shared edges. Where a corner of one polygon lies on an edge of another (a
// T-junction), the GE rounds the long edge and the two short ones a little
// differently and single pixels between them are left undrawn: the sky
// showed through as dots along seams. So, once per level, corners closer
// than kWeld become one point, every edge gets the corners that lie on it,
// and each seg records the corners along it, where its walls are split.
constexpr float kWeld = 0.02f; // map units
// How far from an edge a corner may lie and still be put on it. Node
// builders round: a neighbour's corner can miss the shared edge by a
// tenth of a unit or more. Left out, the two pieces' borders differ by a
// thin wedge neither covers; the graphics chip showed what lies behind (the
// sky) through it, as a line of dots along the edge, the textures either
// side not meeting. On it, the two share the same border.
constexpr float kOnEdge = 0.5f; // map units

// Points bucketed in square cells, for finding those near a place. (A
// flat table of cells, each a list through the points in the order added:
// big maps have hundreds of thousands of cells, and a container per cell
// was most of the work on the PSP.)
class PointGrid
{
public:
    PointGrid(const ZoneVector<Point>& points, float cell) : points_(points), cell_(cell) {}

    void add(int index)
    {
        const Point& p = points_[index];
        if (next_.size() <= static_cast<std::size_t>(index))
            next_.resize(static_cast<std::size_t>(index) + 1, -1);
        next_[index] = -1;
        Cell& c = cell(cellOf(p.x), cellOf(p.y));
        if (c.head < 0)
            c.head = index;
        else
            next_[c.tail] = index;
        c.tail = index;
    }

    // Calls f(index) for the points in the cells overlapping the rectangle
    // (row by row, each cell's in the order added).
    template <typename F>
    void query(float x0, float y0, float x1, float y1, F f) const
    {
        if (used_ == 0)
            return;
        for (long cy = cellOf(y0); cy <= cellOf(y1); ++cy)
            for (long cx = cellOf(x0); cx <= cellOf(x1); ++cx) {
                const Cell* c = find(cx, cy);
                if (c)
                    for (int index = c->head; index >= 0; index = next_[index])
                        f(index);
            }
    }

private:
    struct Cell
    {
        long cx = 0;
        long cy = 0;
        int head = -1; // -1: an empty slot
        int tail = -1;
    };

    // As std::floor, without the library call.
    long cellOf(float v) const
    {
        const float q = v / cell_;
        auto i = static_cast<long>(q);
        if (static_cast<float>(i) > q)
            --i;
        return i;
    }
    std::size_t slot(long cx, long cy) const
    {
        const auto h = static_cast<std::uint32_t>(cx) * 0x9E3779B1u ^
                       static_cast<std::uint32_t>(cy) * 0x85EBCA77u;
        return (h ^ (h >> 15)) & (cells_.size() - 1);
    }
    const Cell* find(long cx, long cy) const
    {
        for (std::size_t i = slot(cx, cy);; i = (i + 1) & (cells_.size() - 1)) {
            const Cell& c = cells_[i];
            if (c.head < 0)
                return nullptr;
            if (c.cx == cx && c.cy == cy)
                return &c;
        }
    }
    // The cell, made if new (its head set by add()).
    Cell& cell(long cx, long cy)
    {
        if ((used_ + 1) * 4 > cells_.size() * 3) // (three quarters full at most)
            grow();
        std::size_t i = slot(cx, cy);
        for (;; i = (i + 1) & (cells_.size() - 1)) {
            Cell& c = cells_[i];
            if (c.head < 0)
                break;
            if (c.cx == cx && c.cy == cy)
                return c;
        }
        ++used_;
        cells_[i].cx = cx;
        cells_[i].cy = cy;
        return cells_[i];
    }
    void grow()
    {
        ZoneVector<Cell> old;
        old.swap(cells_);
        cells_.assign(old.empty() ? 1024 : old.size() * 2, Cell{});
        for (const Cell& c : old)
            if (c.head >= 0) {
                std::size_t i = slot(c.cx, c.cy);
                while (cells_[i].head >= 0)
                    i = (i + 1) & (cells_.size() - 1);
                cells_[i] = c;
            }
    }

    const ZoneVector<Point>& points_;
    float cell_;
    ZoneVector<Cell> cells_;
    std::size_t used_ = 0;
    ZoneVector<int> next_; // [point]: the next in its cell, or -1
};

// The points strictly inside segment a..b, in order from a.
void pointsAlong(const ZoneVector<Point>& points, const PointGrid& grid, Point a, Point b,
                 std::vector<std::pair<float, Point>>& found)
{
    found.clear();
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 4 * kWeld)
        return;
    grid.query(std::min(a.x, b.x) - kOnEdge, std::min(a.y, b.y) - kOnEdge,
               std::max(a.x, b.x) + kOnEdge, std::max(a.y, b.y) + kOnEdge, [&](int index) {
                   const Point& p = points[index];
                   const float along = ((p.x - a.x) * dx + (p.y - a.y) * dy) / length;
                   if (along <= 2 * kWeld || along >= length - 2 * kWeld)
                       return;
                   if (std::fabs((p.x - a.x) * dy - (p.y - a.y) * dx) / length >= kOnEdge)
                       return;
                   found.emplace_back(along, p);
               });
    std::sort(found.begin(), found.end(),
              [](const auto& l, const auto& r) { return l.first < r.first; });
}

void shareEdges()
{
    const std::uint64_t start = platform::system().microseconds();
    const std::size_t cornersBefore = g_points.size();
    // One point for corners closer than kWeld; the map's vertexes come
    // first, so corners on them take their exact position (walls use it).
    // (Each step's grid is freed before the next: the weld grid has a cell
    // a point, megabytes for a big map, and building Legacy of Rust's MAP13
    // ran out of memory after other levels with it kept to the end.)
    ZoneVector<Point> points;
    {
        PointGrid weldGrid(points, 1.0f);
        auto weld = [&](Point p) {
            int found = -1;
            weldGrid.query(p.x - kWeld, p.y - kWeld, p.x + kWeld, p.y + kWeld, [&](int index) {
                if (found < 0 && std::fabs(points[index].x - p.x) < kWeld &&
                    std::fabs(points[index].y - p.y) < kWeld)
                    found = index;
            });
            if (found >= 0)
                return points[found];
            points.push_back(p);
            weldGrid.add(static_cast<int>(points.size()) - 1);
            return p;
        };
        for (int i = 0; i < P_Level().vertexes.size(); ++i)
            weld({toFloat(P_Level().vertexes[i].x), toFloat(P_Level().vertexes[i].y)});
        for (Point& p : g_points)
            p = weld(p);
    }

    {
        PointGrid grid(points, 64.0f);
        for (int i = 0; i < static_cast<int>(points.size()); ++i)
            grid.add(i);

        // Every polygon edge gets the corners that lie on it: first only
        // those added are found (and how many on each edge), then the
        // polygons are spread out in place, from the end. (A second copy of
        // all the corners was 3 MB on Legacy of Rust's MAP13, more than a
        // real PSP had left.)
        ZoneVector<Point> added;
        ZoneVector<unsigned char> addedOnEdge(g_points.size()); // [corner]: on the edge from it
        std::vector<std::pair<float, Point>> found;
        for (const Piece& piece : g_pieces) {
            const std::size_t mark = added.size();
            int count = piece.count;
            for (int k = 0; k < piece.count && count <= kMaxPolygonVertices; ++k) {
                const Point a = g_points[piece.first + k];
                const Point b = g_points[piece.first + (k + 1) % piece.count];
                pointsAlong(points, grid, a, b, found);
                Point last = a;
                int onEdge = 0;
                for (const auto& f : found)
                    if (last.x != f.second.x || last.y != f.second.y) {
                        added.push_back(f.second);
                        last = f.second;
                        ++onEdge;
                    }
                addedOnEdge[piece.first + k] = static_cast<unsigned char>(std::min(onEdge, 255));
                count += onEdge;
            }
            if (count > kMaxPolygonVertices) { // keep it as it was
                added.resize(mark);
                std::fill_n(addedOnEdge.begin() + piece.first, piece.count, 0);
            }
        }
        // (The pieces' corners lie one after another, as storePiece put
        // them: each is moved no nearer the front, read before written over.)
        std::size_t write = g_points.size() + added.size();
        std::size_t take = added.size();
        g_points.resize(write);
        for (std::size_t i = g_pieces.size(); i-- > 0;) {
            Piece& piece = g_pieces[i];
            const std::size_t end = write;
            for (int k = piece.count; k-- > 0;) {
                for (int j = addedOnEdge[piece.first + k]; j > 0; --j)
                    g_points[--write] = added[--take];
                g_points[--write] = g_points[piece.first + k];
            }
            piece.first = static_cast<int>(write);
            piece.count = static_cast<int>(end - write);
        }
        ZoneVector<Point>().swap(added);
        ZoneVector<unsigned char>().swap(addedOnEdge);

        // The corners along each seg: its walls are split there to match.
        const int segCount = P_Level().segs.size();
        g_segPoints.clear();
        g_segPointOffset.assign(static_cast<std::size_t>(segCount) + 1, 0);
        g_segPointBase.assign((static_cast<std::size_t>(segCount) >> kSegBlockShift) + 1, 0);
        auto setFirst = [](int seg, int first) {
            int& base = g_segPointBase[static_cast<std::size_t>(seg >> kSegBlockShift)];
            if ((seg & ((1 << kSegBlockShift) - 1)) == 0)
                base = first;
            // (More corners along 256 segs than two bytes count: not kept
            // so, the level drawn in software.)
            if (first - base > 0xffff)
                throw std::bad_alloc();
            g_segPointOffset[static_cast<std::size_t>(seg)] =
                static_cast<std::uint16_t>(first - base);
        };
        for (int i = 0; i < segCount; ++i) {
            setFirst(i, static_cast<int>(g_segPoints.size()));
            const Point a{toFloat(P_Level().segs[i].v1->x), toFloat(P_Level().segs[i].v1->y)};
            const Point b{toFloat(P_Level().segs[i].v2->x), toFloat(P_Level().segs[i].v2->y)};
            pointsAlong(points, grid, a, b, found);
            for (const auto& f : found)
                g_segPoints.push_back(f.second);
        }
        setFirst(segCount, static_cast<int>(g_segPoints.size()));
    }
    ZoneVector<Point>().swap(points);
    // (The corners are not shrunk to fit: the room spare at their end is a
    // few hundred KiB, and a shrunk copy, made beside them, split up the
    // free memory left for the game.)
    I_Printf("hw: shared edges: %d corners added to polygons, %d to walls, in %u ms\n",
             static_cast<int>(g_points.size() - cornersBefore),
             static_cast<int>(g_segPoints.size()),
             static_cast<unsigned>((platform::system().microseconds() - start) / 1000));
}

// Two pieces' shared edge that almost meets: an edge with no twin the
// other way round, and one of a neighbour's within half a unit at both
// ends: corners worked out from different lines (a wall's, a partition's),
// a node builder's rounding between them, a few hundredths to tenths
// apart. Their corners made one (the first edge's), everywhere they are:
// the edges then twins, no wedge between. (Sorted lists, a cell a unit:
// a big map has hundreds of thousands of edges.)
struct EdgeKey
{
    float ax, ay, bx, by;
};

bool edgeLess(const EdgeKey& l, const EdgeKey& r)
{
    return std::tie(l.ax, l.ay, l.bx, l.by) < std::tie(r.ax, r.ay, r.bx, r.by);
}

void joinNearTwins()
{
    std::vector<EdgeKey> edges;
    edges.reserve(g_points.size());
    for (const Piece& piece : g_pieces)
        for (int k = 0; k < piece.count; ++k) {
            const auto first = static_cast<std::size_t>(piece.first);
            const Point a = g_points[first + static_cast<std::size_t>(k)];
            const Point b = g_points[first + static_cast<std::size_t>((k + 1) % piece.count)];
            edges.push_back({a.x, a.y, b.x, b.y});
        }
    std::sort(edges.begin(), edges.end(), edgeLess);
    // The edges with no twin, by the cell their end lies in.
    struct Open
    {
        std::int64_t cell;
        EdgeKey edge;
    };
    // (y's 32 bits as they are: through a signed number, a negative one's
    // conversion to unsigned is not defined.)
    auto cellOf = [](float x, float y) {
        const auto row = static_cast<std::int32_t>(std::floor(y));
        return (static_cast<std::int64_t>(std::floor(x)) << 32) ^
               static_cast<std::int64_t>(static_cast<std::uint32_t>(row));
    };
    std::vector<Open> open;
    for (const EdgeKey& e : edges)
        if (!std::binary_search(edges.begin(), edges.end(), EdgeKey{e.bx, e.by, e.ax, e.ay},
                                edgeLess))
            open.push_back({cellOf(e.bx, e.by), e});
    std::vector<EdgeKey>().swap(edges);
    std::sort(open.begin(), open.end(),
              [](const Open& l, const Open& r) { return l.cell < r.cell; });
    constexpr float kNear = 0.5f;
    auto near = [](float x1, float y1, float x2, float y2) {
        return std::fabs(x1 - x2) < kNear && std::fabs(y1 - y2) < kNear;
    };
    std::vector<std::pair<Point, Point>> moves; // (from, to)
    for (const Open& o : open) {
        const EdgeKey& e = o.edge;
        // A twin near the other way round: its end near e's start.
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy) {
                const std::int64_t cell =
                    cellOf(e.ax + static_cast<float>(dx), e.ay + static_cast<float>(dy));
                auto it =
                    std::lower_bound(open.begin(), open.end(), cell,
                                     [](const Open& l, std::int64_t c) { return l.cell < c; });
                for (; it != open.end() && it->cell == cell; ++it) {
                    const EdgeKey& f = it->edge;
                    if (&f == &e || !near(e.ax, e.ay, f.bx, f.by) || !near(e.bx, e.by, f.ax, f.ay))
                        continue;
                    // (Once: the pair's first edge in order keeps its corners.)
                    if (!edgeLess(e, f))
                        continue;
                    if (f.bx != e.ax || f.by != e.ay)
                        moves.push_back({{f.bx, f.by}, {e.ax, e.ay}});
                    if (f.ax != e.bx || f.ay != e.by)
                        moves.push_back({{f.ax, f.ay}, {e.bx, e.by}});
                }
            }
    }
    std::vector<Open>().swap(open);
    // Each corner moved once (the first move found for it), everywhere.
    auto pointLess = [](const Point& l, const Point& r) {
        return l.x != r.x ? l.x < r.x : l.y < r.y;
    };
    std::stable_sort(moves.begin(), moves.end(),
                     [&](const auto& l, const auto& r) { return pointLess(l.first, r.first); });
    for (Point& p : g_points) {
        auto it =
            std::lower_bound(moves.begin(), moves.end(), p,
                             [&](const auto& m, const Point& q) { return pointLess(m.first, q); });
        if (it != moves.end() && it->first.x == p.x && it->first.y == p.y)
            p = it->second;
    }
    if (!moves.empty())
        I_Printf("hw: %d corners joined to a neighbour's (edges almost meeting)\n",
                 static_cast<int>(moves.size()));
}

// A piece is drawn as a fan of triangles from its first corner. Corners
// shareEdges added along an edge from that one made triangles of next to
// no area: the graphics chip drew one now and then, of nonsense colour (a
// line of light dots along an edge, on the PSP). Each piece's corners are
// turned (their order round it kept) to start where no triangle of its fan
// is so thin, or where the fewest are.
float twiceArea(const Point& a, const Point& b, const Point& c)
{
    return std::fabs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
}

constexpr float kSliver = 0.5f; // twice a triangle's area, in square units

int sliversFrom(const Point* corners, int count, int start)
{
    int thin = 0;
    for (int j = 1; j + 1 < count; ++j)
        thin += twiceArea(corners[start], corners[(start + j) % count],
                          corners[(start + j + 1) % count]) < kSliver
                    ? 1
                    : 0;
    return thin;
}

void startFans()
{
    for (const Piece& piece : g_pieces) {
        Point* const corners = &g_points[static_cast<std::size_t>(piece.first)];
        int best = 0;
        int fewest = sliversFrom(corners, piece.count, 0);
        for (int k = 1; k < piece.count && fewest > 0; ++k)
            if (const int thin = sliversFrom(corners, piece.count, k); thin < fewest) {
                best = k;
                fewest = thin;
            }
        std::rotate(corners, corners + best, corners + piece.count);
    }
}

// The pieces' corner counts kept, and each subsector's first corner; the
// corners of a subsector's pieces lie one after another (storePiece, then
// shareEdges, keep them so).
void packPieces()
{
    g_pieceCorners.resize(g_pieces.size());
    for (std::size_t i = 0; i < g_pieces.size(); ++i) {
        const Piece& piece = g_pieces[i];
        if (piece.count < 3 || piece.count > kMaxPolygonVertices ||
            (i > 0 && piece.first != g_pieces[i - 1].first + g_pieces[i - 1].count))
            I_Error("hw: floor polygon %d out of order (%d corners from %d)", static_cast<int>(i),
                    piece.count, piece.first);
        g_pieceCorners[i] = static_cast<std::uint8_t>(piece.count);
    }
    for (SubsectorGeometry& geometry : g_subsectorGeometry)
        geometry.firstPoint = geometry.pieceCount > 0
                                  ? g_pieces[static_cast<std::size_t>(geometry.firstPiece)].first
                                  : 0;
    ZoneVector<Piece>().swap(g_pieces);
}

using FixedBox = std::array<fixed_t, 4>;

void growBox(FixedBox& box, const fixed_t* other)
{
    box[BOXTOP] = std::max(box[BOXTOP], other[BOXTOP]);
    box[BOXBOTTOM] = std::min(box[BOXBOTTOM], other[BOXBOTTOM]);
    box[BOXLEFT] = std::min(box[BOXLEFT], other[BOXLEFT]);
    box[BOXRIGHT] = std::max(box[BOXRIGHT], other[BOXRIGHT]);
}

// Whole units, rounded down (up), as kept.
std::int16_t unitsDown(double v)
{
    return static_cast<std::int16_t>(std::clamp(std::floor(v), -32768.0, 32767.0));
}
std::int16_t unitsUp(double v)
{
    return static_cast<std::int16_t>(std::clamp(std::ceil(v), -32768.0, 32767.0));
}

// A box kept in whole units: what it held, rounded outward.
NodeBox wholeUnits(const FixedBox& box)
{
    NodeBox units;
    units[BOXTOP] = unitsUp(static_cast<double>(box[BOXTOP]) / FRACUNIT);
    units[BOXBOTTOM] = unitsDown(static_cast<double>(box[BOXBOTTOM]) / FRACUNIT);
    units[BOXLEFT] = unitsDown(static_cast<double>(box[BOXLEFT]) / FRACUNIT);
    units[BOXRIGHT] = unitsUp(static_cast<double>(box[BOXRIGHT]) / FRACUNIT);
    return units;
}

// The box of everything below a node's child; fills g_nodeBoxes on the way.
FixedBox geometryBox(int child)
{
    FixedBox box;
    box[BOXTOP] = box[BOXRIGHT] = INT_MIN;
    box[BOXBOTTOM] = box[BOXLEFT] = INT_MAX;
    if (child & NF_SUBSECTOR) {
        const SubsectorGeometry& geometry =
            g_subsectorGeometry[child == -1 ? 0 : child & ~NF_SUBSECTOR];
        // A unit of margin covers the rounding to fixed point.
        auto toFixed = [](float v) {
            return static_cast<fixed_t>(std::clamp(v, -32767.0f, 32767.0f) * FRACUNIT);
        };
        forEachPiece(geometry, [&](const Point* corners, int count) {
            for (int k = 0; k < count; ++k) {
                const Point& p = corners[k];
                FixedBox point;
                point[BOXTOP] = toFixed(p.y + 1);
                point[BOXBOTTOM] = toFixed(p.y - 1);
                point[BOXLEFT] = toFixed(p.x - 1);
                point[BOXRIGHT] = toFixed(p.x + 1);
                growBox(box, point.data());
            }
        });
        return box;
    }
    for (int side = 0; side < 2; ++side) {
        FixedBox below = geometryBox(P_Level().nodes[child].children[side]);
        fixed_t nodeBox[4];
        P_NodeBox(child, side, nodeBox);
        growBox(below, nodeBox);
        g_nodeBoxes[static_cast<std::size_t>(child) * 2 + side] = wholeUnits(below);
        growBox(box, below.data());
    }
    return box;
}

// SubsectorGeometry's box: everything drawSubsector draws but the things.
void subsectorBounds()
{
    for (int i = 0; i < P_Level().subsectors.size(); ++i) {
        SubsectorGeometry& geometry = g_subsectorGeometry[i];
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        auto add = [&](float x, float y) {
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            y0 = std::min(y0, y);
            y1 = std::max(y1, y);
        };
        forEachPiece(geometry, [&](const Point* corners, int count) {
            for (int j = 0; j < count; ++j)
                add(corners[j].x, corners[j].y);
        });
        const subsector_t& sub = P_Level().subsectors[i];
        for (int k = 0; k < sub.numlines; ++k) {
            const seg_t& seg = P_Level().segs[sub.firstline + k];
            add(toFloat(seg.v1->x), toFloat(seg.v1->y));
            add(toFloat(seg.v2->x), toFloat(seg.v2->y));
        }
        geometry.minX = unitsDown(x0 - 1.0);
        geometry.minY = unitsDown(y0 - 1.0);
        geometry.maxX = unitsUp(x1 + 1.0);
        geometry.maxY = unitsUp(y1 + 1.0);
    }
}

// Builds the level geometry from the map (see buildNode, shareEdges).
void buildLevelGeometry()
{
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (int i = 0; i < P_Level().vertexes.size(); ++i) {
        x0 = std::min<double>(x0, toFloat(P_Level().vertexes[i].x));
        x1 = std::max<double>(x1, toFloat(P_Level().vertexes[i].x));
        y0 = std::min<double>(y0, toFloat(P_Level().vertexes[i].y));
        y1 = std::max<double>(y1, toFloat(P_Level().vertexes[i].y));
    }
    const DPolygon box{corner(x0 - 64, y0 - 64), corner(x1 + 64, y0 - 64), corner(x1 + 64, y1 + 64),
                       corner(x0 - 64, y1 + 64)};
    auto& clock = platform::system();
    std::uint64_t mark = clock.microseconds();
    auto lap = [&clock, &mark]() {
        const std::uint64_t now = clock.microseconds();
        const int ms = static_cast<int>((now - mark) / 1000);
        mark = now;
        return ms;
    };
    if (P_Level().nodes.size() == 0)
        buildSubsector(0, box);
    else
        buildNode(P_Level().nodes.size() - 1, box);
    g_prepareTimes.polygons = lap();
    shareEdges();
    joinNearTwins();
    startFans();
    packPieces();
    g_prepareTimes.edges = lap();
    subsectorBounds();
    g_nodeBoxes.assign(static_cast<std::size_t>(P_Level().nodes.size()) * 2, {});
    if (P_Level().nodes.size() > 0)
        geometryBox(P_Level().nodes.size() - 1);
    g_prepareTimes.boxes = lap();
}

void buildGeometryUnchecked()
{
    g_grid = lightGrid();
    g_points.clear();
    g_pieces.clear();
    g_pieceCorners.clear();
    g_subsectorGeometry.assign(P_Level().subsectors.size(), {});
    auto& clock = platform::system();
    const std::uint64_t key = geometryKey();
    // -nogeocache: always built.
    const bool useCache = M_CheckParm("-nogeocache") == 0;
    const std::uint64_t readStart = clock.microseconds();
    if (useCache && readCachedGeometry(key)) {
        g_prepareTimes = {static_cast<int>((clock.microseconds() - readStart) / 1000), 0, 0};
        I_Printf("hw: level geometry read from the cache in %d ms\n", g_prepareTimes.polygons);
    } else {
        buildLevelGeometry();
        if (useCache) {
            const std::uint64_t writeStart = clock.microseconds();
            if (writeCachedGeometry(key))
                I_Printf("hw: level geometry kept for next time (written in the background), "
                         "%d ms here\n",
                         static_cast<int>((clock.microseconds() - writeStart) / 1000));
        }
    }
    g_geometryValid = true;
    if (M_CheckParm("-geomhash"))
        I_Printf("hw: geometry digest %08x\n", static_cast<unsigned>(geometryDigest()));


    // Summary in the log: areas left without a floor polygon show the sky
    // through the floor.
    int empty = 0;
    for (int i = 0; i < P_Level().subsectors.size(); ++i) {
        if (g_subsectorGeometry[i].pieceCount > 0)
            continue;
        if (++empty <= 5) {
            const seg_t& seg = P_Level().segs[P_Level().subsectors[i].firstline];
            I_Printf("hw: subsector %d (sector %d, %d segs, near %d,%d) has no floor polygon\n", i,
                     static_cast<int>(P_Level().subsectors[i].sector - P_Level().sectors),
                     P_Level().subsectors[i].numlines, seg.v1->x >> FRACBITS,
                     seg.v1->y >> FRACBITS);
        }
    }
    I_Printf("hw: level geometry: %d subsectors, %d polygons, %d without a floor\n",
             P_Level().subsectors.size(), static_cast<int>(g_pieceCorners.size()), empty);
    // (What it takes, a part each: their capacity, as allocated.)
    const auto kib = [](const auto& v) {
        return static_cast<int>(v.capacity() * sizeof(v[0]) / 1024);
    };
    I_Printf("hw: level geometry's memory: points %d KiB (%d), pieces %d, subsectors %d, seg "
             "points %d (%d), their firsts %d, node boxes %d (%d) KiB\n",
             kib(g_points), static_cast<int>(g_points.size()), kib(g_pieceCorners),
             kib(g_subsectorGeometry), kib(g_segPoints), static_cast<int>(g_segPoints.size()),
             kib(g_segPointBase) + kib(g_segPointOffset), kib(g_nodeBoxes),
             static_cast<int>(g_nodeBoxes.size()));
}

// ---------------------------------------------------------------------------

} // namespace

// Frees the level geometry's memory (not only empties it).
void releaseGeometry()
{
    releaseKeptGeometry(); // (built from it)
    g_geometryValid = false;
    DC_FinishWrites(); // (the last level's still being written from them)
    ZoneVector<Point>().swap(g_points);
    ZoneVector<Piece>().swap(g_pieces);
    ZoneVector<std::uint8_t>().swap(g_pieceCorners);
    ZoneVector<SubsectorGeometry>().swap(g_subsectorGeometry);
    ZoneVector<Point>().swap(g_segPoints);
    ZoneVector<int>().swap(g_segPointBase);
    ZoneVector<std::uint16_t>().swap(g_segPointOffset);
    ZoneVector<NodeBox>().swap(g_nodeBoxes);
}

// Builds the level geometry, or gives up on it, freeing what it took, when
// it does not fit in memory. The last level's is freed first: its arrays,
// kept and grown level after level, left a big map's no room in one piece
// (PREPARE CACHE: Legacy of Rust's MAP13 after twelve others).
void buildGeometry()
{
    const MemScope owner(MemOwner::HwGeometry);
    releaseGeometry();
    const std::size_t largest = platform::system().largestHeapBlock();
    I_Printf("hw: before the geometry: the largest free block %zu KiB, the zone's free %d KiB\n",
             largest / 1024, Z_FreeMemory() / 1024);
    try {
        // -nohwgeometry (tests): as if it did not fit, the level drawn in
        // software with the hardware renderer chosen (a 32 MB PSP's big maps).
        if (M_CheckParm("-nohwgeometry"))
            throw std::bad_alloc();
        buildGeometryUnchecked();
        if (const std::size_t after = platform::system().largestHeapBlock())
            I_Printf("hw: the largest free block %zu KiB before the geometry, %zu KiB after\n",
                     largest / 1024, after / 1024);
    } catch (const std::bad_alloc&) {
        g_geometryTooBig = true;
        releaseGeometry();
        I_Printf("hw: not enough memory for this level's geometry (the largest free block %zu "
                 "KiB, the zone's free %d KiB): drawn in software\n",
                 largest / 1024, Z_FreeMemory() / 1024);
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_nodeBoxes, g_segPoints, g_nodePolygons, g_prepareTimes, g_geometryValid, g_segPointBase,
         g_segPointOffset, g_geometryTooBig, g_subsectorGeometry, g_grid, g_pieces, g_pieceCorners,
         g_points);

} // namespace engine::hw
