// SPDX-License-Identifier: GPL-2.0-or-later
//
// Bots' map grid and paths (b_nav.h). After Doom Legacy's bots: cells a
// marine's width apart, each the sector its middle is in (or none: a wall
// too close to stand), joined to its eight neighbours unless a wall, a
// line a player may not cross or a line that ends the level or teleports
// once is between; the lines between two sectors crossed are kept, to be
// judged as a path is looked for (a step too high, too little room: a
// closed door, a raised lift; a teleporter's line, crossed from its front).
// Teleporters a player sets off each time are links instead, from the cells
// in front of the line to the cell a player arrives in. Paths: A* over the
// cells and links.
#include "bot/b_nav.h"
#include "core/per_game.h"

#include "core/doomdata.h"
#include "core/info.h"
#include "core/tables.h"
#include "game/g_session.h"
#include "platform/Platform.h"
#include "play/p_level.h"
#include "play/p_local.h"
#include "render/r_main.h"
#include "sys/i_system.h"
#include "play/p_rules.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace engine {

namespace {

constexpr int kMaxCells = 160000; // (past it, the cells are made bigger)
constexpr int kClearance = 14;    // map units: a marine's radius (16), a little less
constexpr fixed_t kMaxStep = 24 * FRACUNIT;
constexpr fixed_t kHeadroom = 56 * FRACUNIT;
constexpr int kMaxExpanded = 12000; // cells a search looks at, at most (over tics)
constexpr std::uint32_t kBlocked = 0xffffffffU;
constexpr int kPast = 24; // map units: how far past a teleporter's line a path's point is

// A cell's flags.
constexpr std::uint8_t kHurts = 1;  // its floor hurts (nukage, lava)
constexpr std::uint8_t kLinked = 2; // a teleporter's link starts in it

// The eight directions; a cell keeps the edges of the first four, the
// others are a neighbour's (the opposite of d is d + 4, wrapped).
constexpr int kDx[8] = {1, 0, 1, -1, -1, 0, -1, 1};
constexpr int kDy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

// A teleporter's jump: from a cell in front of its line, past the line
// (x, y: where to walk to), to the cell a player arrives in.
struct Link
{
    int from = 0;
    int to = 0;
    int line = 0;
    int cost = 0;
    fixed_t x = 0;
    fixed_t y = 0;
};

struct Grid
{
    // Which level it is of.
    int episode = -1;
    int map = -1;
    int lineCount = -1;
    int sectorCount = -1;
    std::int64_t vertexSum = 0;

    int cell = 32; // map units
    int orgX = 0;
    int orgY = 0;
    int width = 0;
    int height = 0;
    std::vector<int> sector;         // each cell's (-1: can't be stood in)
    std::vector<std::uint8_t> flags; // kHurts, kLinked
    // Each sector's: a door opened by USE (no key), or a lift lowered by a
    // switch: closed or up, it does not block a path.
    std::vector<std::uint8_t> openable;
    std::vector<std::uint32_t> edges; // 4 a cell: 0 open, kBlocked, else 1 + pool index
    // For an edge's crossings: their count, then each line << 1 | the side
    // of it the edge starts on.
    std::vector<std::uint32_t> pool;
    std::vector<Link> links; // in the order of the cells they start in

    // A search's. (A cell's `from` below -1: it was arrived in by link
    // -2 - from.)
    std::vector<int> cost;
    std::vector<int> from;
    std::vector<std::uint32_t> stamp;
    std::uint32_t search = 0;
    std::vector<std::uint32_t> lineSeen;
    std::uint32_t lineStamp = 0;
};

Grid g_grid;

int mapUnits(fixed_t v)
{
    return v >> FRACBITS;
}

int sign(std::int64_t v)
{
    return (v > 0) - (v < 0);
}

// > 0: c is left of a->b.
std::int64_t orient(int ax, int ay, int bx, int by, int cx, int cy)
{
    return (static_cast<std::int64_t>(bx) - ax) * (static_cast<std::int64_t>(cy) - ay) -
           (static_cast<std::int64_t>(by) - ay) * (static_cast<std::int64_t>(cx) - ax);
}

struct Segment
{
    int x0, y0, x1, y1;
};

Segment lineSegment(const line_t& line)
{
    return {mapUnits(line.v1->x), mapUnits(line.v1->y), mapUnits(line.v2->x), mapUnits(line.v2->y)};
}

bool segmentsCross(const Segment& a, const Segment& b)
{
    if (std::max(a.x0, a.x1) < std::min(b.x0, b.x1) ||
        std::max(b.x0, b.x1) < std::min(a.x0, a.x1) ||
        std::max(a.y0, a.y1) < std::min(b.y0, b.y1) || std::max(b.y0, b.y1) < std::min(a.y0, a.y1))
        return false;
    const int o1 = sign(orient(a.x0, a.y0, a.x1, a.y1, b.x0, b.y0));
    const int o2 = sign(orient(a.x0, a.y0, a.x1, a.y1, b.x1, b.y1));
    const int o3 = sign(orient(b.x0, b.y0, b.x1, b.y1, a.x0, a.y0));
    const int o4 = sign(orient(b.x0, b.y0, b.x1, b.y1, a.x1, a.y1));
    if (o1 == 0 && o2 == 0)
        return false; // (along the line, not across)
    return o1 * o2 <= 0 && o3 * o4 <= 0;
}

bool lineTouchesBox(const Segment& s, int left, int bottom, int right, int top)
{
    if (std::max(s.x0, s.x1) < left || std::min(s.x0, s.x1) > right ||
        std::max(s.y0, s.y1) < bottom || std::min(s.y0, s.y1) > top)
        return false;
    const int a = sign(orient(s.x0, s.y0, s.x1, s.y1, left, bottom));
    const int b = sign(orient(s.x0, s.y0, s.x1, s.y1, right, bottom));
    const int c = sign(orient(s.x0, s.y0, s.x1, s.y1, right, top));
    const int d = sign(orient(s.x0, s.y0, s.x1, s.y1, left, top));
    return !((a > 0 && b > 0 && c > 0 && d > 0) || (a < 0 && b < 0 && c < 0 && d < 0));
}

// Every line in the blockmap's blocks over a box (map units), once each.
template <typename F>
void forLinesNear(int left, int bottom, int right, int top, F&& visit)
{
    Grid& g = g_grid;
    if (++g.lineStamp == 0) {
        std::fill(g.lineSeen.begin(), g.lineSeen.end(), 0);
        g.lineStamp = 1;
    }
    const int ox = mapUnits(P_Level().bmaporgx);
    const int oy = mapUnits(P_Level().bmaporgy);
    const int bx0 = std::max(0, (left - ox) >> 7);
    const int bx1 = std::min(bmapwidth - 1, (right - ox) >> 7);
    const int by0 = std::max(0, (bottom - oy) >> 7);
    const int by1 = std::min(bmapheight - 1, (top - oy) >> 7);
    for (int by = by0; by <= by1; ++by)
        for (int bx = bx0; bx <= bx1; ++bx)
            for (const int* list = blockmaplump + blockmap[by * bmapwidth + bx]; *list != -1;
                 ++list) {
                const int n = *list;
                if (n < 0 || n >= P_Level().lines.size() || g.lineSeen[n] == g.lineStamp)
                    continue;
                g.lineSeen[n] = g.lineStamp;
                visit(n, P_Level().lines[n]);
            }
}

// A line that ends the level or teleports a player once when walked over:
// bots keep off (a teleporter used up would be gone for everyone; crossed
// from its back, the original games use it up too). Boom's lines are plain
// lines in a level that is not Boom's; those that teleport only monsters
// are to a player.
bool avoided(const line_t& line)
{
    switch (line.special) {
    case 52: // exits
    case 124:
    case 197:
    case 198:
    case 39: // teleports once
        return true;
    case 207:
    case 243:
    case 262:
        return P_Rules().boom;
    default:
        return false;
    }
}

// A teleporter a player sets off each time it walks over the line from its
// front (WR): to a teleport destination thing in a sector of the line's
// tag, or (Boom's line to line ones) to another line of its tag.
enum class Teleporter
{
    None,
    ToThing,
    ToLine,
    ToLineReversed,
};

Teleporter teleporter(const line_t& line)
{
    switch (line.special) {
    case 97:
        return Teleporter::ToThing;
    case 208: // (silent)
        return P_Rules().boom ? Teleporter::ToThing : Teleporter::None;
    case 244:
        return P_Rules().boom ? Teleporter::ToLine : Teleporter::None;
    case 263:
        return P_Rules().boom ? Teleporter::ToLineReversed : Teleporter::None;
    default:
        return Teleporter::None;
    }
}

// A door opened by USE on this line, no key needed (on the line's back
// sector).
bool usedDoor(const line_t& line)
{
    switch (line.special) {
    case 1:
    case 31:
    case 117:
    case 118:
        return true;
    default:
        return false;
    }
}

// A switch lowering a lift (the sectors of the line's tag).
bool liftSwitch(const line_t& line)
{
    switch (line.special) {
    case 21:
    case 62:
    case 122:
    case 123:
        return line.tag != 0;
    default:
        return false;
    }
}

bool blocksStanding(const line_t& line)
{
    return !line.backsector || (line.flags & ML_BLOCKING) != 0;
}

bool hurtsFloor(const sector_t& sector)
{
    switch (sector.special) {
    case 4:
    case 5:
    case 7:
    case 11:
    case 16:
        return true;
    default:
        return P_Rules().boom && sector.special >= 32 && (sector.special & 0x60) != 0;
    }
}

int centerX(int cx)
{
    return g_grid.orgX + cx * g_grid.cell + g_grid.cell / 2;
}

int centerY(int cy)
{
    return g_grid.orgY + cy * g_grid.cell + g_grid.cell / 2;
}

int cellAt(int x, int y)
{
    const Grid& g = g_grid;
    if (x < g.orgX || y < g.orgY)
        return -1;
    const int cx = (x - g.orgX) / g.cell;
    const int cy = (y - g.orgY) / g.cell;
    if (cx >= g.width || cy >= g.height)
        return -1;
    return cy * g.width + cx;
}

// The standable cell nearest a point (a few cells around at most; -1 none).
int nearestCell(int x, int y)
{
    const Grid& g = g_grid;
    const int here = cellAt(x, y);
    if (here >= 0 && g.sector[here] >= 0)
        return here;
    const int cx = (x - g.orgX) / g.cell;
    const int cy = (y - g.orgY) / g.cell;
    int best = -1;
    std::int64_t bestDist = 0;
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
            const int nx = cx + dx;
            const int ny = cy + dy;
            if (nx < 0 || ny < 0 || nx >= g.width || ny >= g.height)
                continue;
            const int index = ny * g.width + nx;
            if (g.sector[index] < 0)
                continue;
            const std::int64_t ex = centerX(nx) - x;
            const std::int64_t ey = centerY(ny) - y;
            const std::int64_t dist = ex * ex + ey * ey;
            if (best < 0 || dist < bestDist) {
                best = index;
                bestDist = dist;
            }
        }
    return best;
}

// Where a teleporter to a thing sends a player, found as the game finds
// it: the first teleport destination in the first sector of the line's tag
// that has one (null: none).
const mobj_t* destinationThing(const line_t& line)
{
    const Level& level = P_Level();
    for (int i = 0; i < level.sectors.size(); ++i) {
        if (level.sectors[i].tag != line.tag)
            continue;
        for (const mobj_t* m : P_Mobjs())
            if (m->type == MT_TELEPORTMAN && m->subsector->sector == &level.sectors[i])
                return m;
    }
    return nullptr;
}

// A line to line teleporter's way out: the first other two-sided line of
// its tag (null: none).
const line_t* exitLine(int n)
{
    const Level& level = P_Level();
    for (int i = 0; i < level.lines.size(); ++i)
        if (i != n && level.lines[i].tag == level.lines[n].tag && level.lines[i].backsector)
            return &level.lines[i];
    return nullptr;
}

// The links of the teleporters a player sets off each time: from every
// standable cell close in front of the line (the side the game teleports
// from; the line's middle part ahead of it, nothing in the way) to the
// cell a player arrives in. The destination things never move, so where
// each sends a player is known once; what can change (the steps over the
// line, the room where it arrives) is judged as a path is looked for.
void buildLinks()
{
    Grid& g = g_grid;
    const Level& level = P_Level();
    const int reach = g.cell * 3 / 2;
    for (int n = 0; n < level.lines.size(); ++n) {
        const line_t& line = level.lines[n];
        const Teleporter kind = teleporter(line);
        if (kind == Teleporter::None || line.tag == 0 || blocksStanding(line))
            continue;
        const Segment s = lineSegment(line);
        const double dx = s.x1 - s.x0;
        const double dy = s.y1 - s.y0;
        const double length = std::sqrt(dx * dx + dy * dy);
        if (length < 1.0)
            continue;
        const mobj_t* thing = kind == Teleporter::ToThing ? destinationThing(line) : nullptr;
        const line_t* exit = kind == Teleporter::ToThing ? nullptr : exitLine(n);
        if (!thing && !exit)
            continue;
        // (The original teleporter, 97, holds a player still half a second.)
        const int cost = 10 + (line.special == 97 ? 45 : 0);
        const double margin = std::min(16.0, length / 4) / length;
        const int cx0 = std::max(0, (std::min(s.x0, s.x1) - reach - g.orgX) / g.cell);
        const int cx1 = std::min(g.width - 1, (std::max(s.x0, s.x1) + reach - g.orgX) / g.cell);
        const int cy0 = std::max(0, (std::min(s.y0, s.y1) - reach - g.orgY) / g.cell);
        const int cy1 = std::min(g.height - 1, (std::max(s.y0, s.y1) + reach - g.orgY) / g.cell);
        for (int cy = cy0; cy <= cy1; ++cy)
            for (int cx = cx0; cx <= cx1; ++cx) {
                const int index = cy * g.width + cx;
                if (g.sector[index] < 0)
                    continue;
                const int ax = centerX(cx);
                const int ay = centerY(cy);
                const std::int64_t o = orient(s.x0, s.y0, s.x1, s.y1, ax, ay);
                const double t = ((ax - s.x0) * dx + (ay - s.y0) * dy) / (length * length);
                if (o >= 0 || t < 0.0 || t > 1.0 || static_cast<double>(-o) / length > reach)
                    continue;
                // Walked to: a point past the line, off its ends.
                const double along = std::clamp(t, margin, 1.0 - margin);
                const auto px =
                    static_cast<int>(std::lround(s.x0 + along * dx - dy / length * kPast));
                const auto py =
                    static_cast<int>(std::lround(s.y0 + along * dy + dx / length * kPast));
                const Segment walk{ax, ay, px, py};
                bool clear = true;
                forLinesNear(std::min(ax, px), std::min(ay, py), std::max(ax, px), std::max(ay, py),
                             [&](int m, const line_t& other) {
                                 if (clear && m != n && segmentsCross(walk, lineSegment(other)) &&
                                     (blocksStanding(other) || avoided(other) ||
                                      teleporter(other) != Teleporter::None))
                                     clear = false;
                             });
                if (!clear)
                    continue;
                int to = -1;
                if (thing) {
                    to = nearestCell(mapUnits(thing->x), mapUnits(thing->y));
                } else {
                    // As the game: as far along the exit line (from its other
                    // end), out on the side it is gone through to (a player
                    // stepping down: its lower side).
                    const Segment e = lineSegment(*exit);
                    const double ex = e.x1 - e.x0;
                    const double ey = e.y1 - e.y0;
                    const double exitLength = std::max(1.0, std::sqrt(ex * ex + ey * ey));
                    const double pos = kind == Teleporter::ToLineReversed ? 1.0 - along : along;
                    const bool back =
                        kind == Teleporter::ToLineReversed ||
                        exit->frontsector->floorheight < exit->backsector->floorheight;
                    const double out = back ? kPast : -kPast; // (to the left: its back)
                    to = nearestCell(
                        static_cast<int>(std::lround(e.x1 - pos * ex - ey / exitLength * out)),
                        static_cast<int>(std::lround(e.y1 - pos * ey + ex / exitLength * out)));
                }
                if (to < 0 || to == index)
                    continue;
                g.links.push_back({index, to, n, cost, px * FRACUNIT, py * FRACUNIT});
            }
    }
    std::stable_sort(g.links.begin(), g.links.end(),
                     [](const Link& a, const Link& b) { return a.from < b.from; });
    for (const Link& link : g.links)
        g.flags[link.from] |= kLinked;
}

void build()
{
    Grid& g = g_grid;
    const Level& level = P_Level();
    const std::uint64_t began = platform::system().microseconds();
    int minX = 1 << 30;
    int minY = 1 << 30;
    int maxX = -(1 << 30);
    int maxY = -(1 << 30);
    for (const vertex_t& v : level.vertexes) {
        minX = std::min(minX, mapUnits(v.x));
        minY = std::min(minY, mapUnits(v.y));
        maxX = std::max(maxX, mapUnits(v.x));
        maxY = std::max(maxY, mapUnits(v.y));
    }
    g.cell = 32;
    for (;;) {
        g.width = (maxX - minX) / g.cell + 1;
        g.height = (maxY - minY) / g.cell + 1;
        if (static_cast<std::int64_t>(g.width) * g.height <= kMaxCells)
            break;
        g.cell *= 2;
    }
    g.orgX = minX;
    g.orgY = minY;
    const int cells = g.width * g.height;
    g.sector.assign(cells, -1);
    g.flags.assign(cells, 0);
    g.edges.assign(static_cast<std::size_t>(cells) * 4, kBlocked);
    g.pool.clear();
    g.links.clear();
    g.cost.assign(cells, 0);
    g.from.assign(cells, -1);
    g.stamp.assign(cells, 0);
    g.search = 0;
    g.lineSeen.assign(level.lines.size(), 0);
    g.lineStamp = 0;
    g.openable.assign(level.sectors.size(), 0);
    for (const line_t& line : level.lines) {
        if (usedDoor(line) && line.backsector)
            g.openable[line.backsector - level.sectors] = 1;
        if (liftSwitch(line))
            for (int i = 0; i < level.sectors.size(); ++i)
                if (level.sectors[i].tag == line.tag)
                    g.openable[i] = 1;
    }

    // Where a marine can stand.
    int standable = 0;
    for (int cy = 0; cy < g.height; ++cy)
        for (int cx = 0; cx < g.width; ++cx) {
            const int x = centerX(cx);
            const int y = centerY(cy);
            const subsector_t* sub = R_PointInSubsector(x << FRACBITS, y << FRACBITS);
            if (!sub || !sub->sector)
                continue;
            bool clear = true;
            forLinesNear(x - kClearance, y - kClearance, x + kClearance, y + kClearance,
                         [&](int, const line_t& line) {
                             if (clear && blocksStanding(line) &&
                                 lineTouchesBox(lineSegment(line), x - kClearance, y - kClearance,
                                                x + kClearance, y + kClearance))
                                 clear = false;
                         });
            if (!clear)
                continue;
            const int index = cy * g.width + cx;
            g.sector[index] = static_cast<int>(sub->sector - level.sectors);
            g.flags[index] = hurtsFloor(*sub->sector) ? kHurts : 0;
            ++standable;
        }

    // The edges, and the lines they cross.
    std::vector<std::uint32_t> crossings;
    for (int cy = 0; cy < g.height; ++cy)
        for (int cx = 0; cx < g.width; ++cx) {
            const int index = cy * g.width + cx;
            if (g.sector[index] < 0)
                continue;
            for (int d = 0; d < 4; ++d) {
                const int nx = cx + kDx[d];
                const int ny = cy + kDy[d];
                if (nx < 0 || ny < 0 || nx >= g.width || ny >= g.height ||
                    g.sector[ny * g.width + nx] < 0)
                    continue;
                const Segment walk{centerX(cx), centerY(cy), centerX(nx), centerY(ny)};
                bool blocked = false;
                crossings.clear();
                forLinesNear(
                    std::min(walk.x0, walk.x1), std::min(walk.y0, walk.y1),
                    std::max(walk.x0, walk.x1), std::max(walk.y0, walk.y1),
                    [&](int n, const line_t& line) {
                        if (blocked)
                            return;
                        const Segment s = lineSegment(line);
                        if (!segmentsCross(walk, s))
                            return;
                        if (blocksStanding(line) || avoided(line)) {
                            blocked = true;
                            return;
                        }
                        // The side the walk starts on (0 the front, as
                        // P_PointOnLineSide); on the line: the other
                        // side from its end.
                        const std::int64_t o = orient(s.x0, s.y0, s.x1, s.y1, walk.x0, walk.y0);
                        const std::int64_t oEnd = orient(s.x0, s.y0, s.x1, s.y1, walk.x1, walk.y1);
                        const unsigned side = o != 0 ? (o < 0 ? 0U : 1U) : (oEnd < 0 ? 1U : 0U);
                        crossings.push_back(static_cast<std::uint32_t>(n) << 1 | side);
                    });
                std::uint32_t& edge = g.edges[static_cast<std::size_t>(index) * 4 + d];
                if (blocked) {
                    edge = kBlocked;
                } else if (crossings.empty()) {
                    edge = 0;
                } else {
                    edge = static_cast<std::uint32_t>(g.pool.size()) + 1;
                    g.pool.push_back(static_cast<std::uint32_t>(crossings.size()));
                    g.pool.insert(g.pool.end(), crossings.begin(), crossings.end());
                }
            }
        }
    buildLinks();
    const auto ms = static_cast<unsigned>((platform::system().microseconds() - began) / 1000);
    I_Printf("bots: map grid %dx%d of %d units, %d cells to stand in, %d teleporter links, built "
             "in %u ms\n",
             g.width, g.height, g.cell, standable, static_cast<int>(g.links.size()), ms);
}

bool roomIn(int index)
{
    const sector_t& s = P_Level().sectors[g_grid.sector[index]];
    return s.ceilingheight - s.floorheight >= kHeadroom;
}

bool openable(const sector_t* s)
{
    return s && g_grid.openable[s - P_Level().sectors] != 0;
}

// Whether the edge from cell `index` in direction d can be walked now; a
// door to open or a lift to lower on the way adds to `wait`.
bool edgeOpen(int index, int d, int to, int& wait)
{
    const Grid& g = g_grid;
    std::uint32_t code = 0;
    bool reversed = false;
    if (d < 4) {
        code = g.edges[static_cast<std::size_t>(index) * 4 + d];
    } else {
        code = g.edges[static_cast<std::size_t>(to) * 4 + (d - 4)];
        reversed = true;
    }
    const Level& level = P_Level();
    if (code == kBlocked)
        return false;
    if (!roomIn(to)) {
        if (!openable(&level.sectors[g.sector[to]]))
            return false;
        wait += 30;
    }
    if (code == 0) {
        if (level.sectors[g.sector[to]].floorheight - level.sectors[g.sector[index]].floorheight <=
            kMaxStep)
            return true;
        wait += 30;
        return openable(&level.sectors[g.sector[to]]);
    }
    const std::uint32_t count = g.pool[code - 1];
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t c = g.pool[code + i];
        const line_t& line = level.lines[static_cast<int>(c >> 1)];
        const unsigned side = (c & 1U) ^ (reversed ? 1U : 0U);
        if (side == 0 && teleporter(line) != Teleporter::None)
            return false; // (a teleporter's jump: by its link)
        const sector_t* fromSector = side == 0 ? line.frontsector : line.backsector;
        const sector_t* toSector = side == 0 ? line.backsector : line.frontsector;
        if (!fromSector || !toSector)
            return false;
        const fixed_t top = std::min(fromSector->ceilingheight, toSector->ceilingheight);
        const fixed_t bottom = std::max(fromSector->floorheight, toSector->floorheight);
        if (top - bottom < kHeadroom ||
            toSector->floorheight - fromSector->floorheight > kMaxStep) {
            if (!openable(fromSector) && !openable(toSector))
                return false;
            wait += 30;
        }
    }
    return true;
}

// Whether a teleporter's link can be taken now: its line stepped over from
// the front, room where it arrives.
bool linkOpen(const Link& link)
{
    const line_t& line = P_Level().lines[link.line];
    const sector_t* front = line.frontsector;
    const sector_t* back = line.backsector;
    if (!front || !back)
        return false;
    const fixed_t top = std::min(front->ceilingheight, back->ceilingheight);
    const fixed_t bottom = std::max(front->floorheight, back->floorheight);
    return top - bottom >= kHeadroom && back->floorheight - front->floorheight <= kMaxStep &&
           roomIn(link.to);
}

// Whether a step from cell index in direction d is open now (diagonals: the
// two cells beside it standable too, not cutting a corner).
bool stepOpen(int index, int d, int& to, int& wait)
{
    const Grid& g = g_grid;
    const int cx = index % g.width + kDx[d];
    const int cy = index / g.width + kDy[d];
    if (cx < 0 || cy < 0 || cx >= g.width || cy >= g.height)
        return false;
    to = cy * g.width + cx;
    if (g.sector[to] < 0)
        return false;
    if (kDx[d] != 0 && kDy[d] != 0) {
        const int x0 = index % g.width;
        const int y0 = index / g.width;
        if (g.sector[y0 * g.width + cx] < 0 || g.sector[cy * g.width + x0] < 0)
            return false;
    }
    return edgeOpen(index, d, to, wait);
}

int estimate(int a, int b)
{
    const int w = g_grid.width;
    const int dx = std::abs(a % w - b % w);
    const int dy = std::abs(a / w - b / w);
    return 10 * std::max(dx, dy) + 4 * std::min(dx, dy);
}

struct Open
{
    int f;
    int cost;
    int cell;
    bool operator>(const Open& o) const { return f > o.f; }
};

// Searches, one at a time (the grid's cost and from arrays are theirs),
// each given part of a tic's budget until done; the bots' in turn.
constexpr int kOwners = 8;

struct Wanted
{
    bool queued = false;
    fixed_t x = 0;
    fixed_t y = 0;
    fixed_t goalX = 0;
    fixed_t goalY = 0;
};

struct Active
{
    int start = -1;
    int goal = -1;
    fixed_t goalX = 0;
    fixed_t goalY = 0;
    std::vector<Open> open;
    int closest = -1;
    int closestEstimate = 0;
    int expanded = 0;
};

struct Searches
{
    Wanted wanted[kOwners];
    NavResult done[kOwners] = {};
    std::vector<NavPoint> paths[kOwners];
    int active = -1; // whose search is going (-1: none)
    int turn = 0;    // whose request is looked at first next
    Active search;
};

Searches g_searches;

void forgetSearches()
{
    g_searches.active = -1;
    for (int i = 0; i < kOwners; ++i) {
        g_searches.wanted[i].queued = false;
        g_searches.done[i] = NavResult::None;
        g_searches.paths[i].clear();
    }
}

// The next request begun (false: none waiting).
bool beginNext()
{
    Searches& q = g_searches;
    Grid& g = g_grid;
    for (int i = 0; i < kOwners; ++i) {
        const int owner = (q.turn + i) % kOwners;
        Wanted& w = q.wanted[owner];
        if (!w.queued)
            continue;
        w.queued = false;
        q.turn = owner + 1;
        Active& a = q.search;
        a.start = g.width ? nearestCell(mapUnits(w.x), mapUnits(w.y)) : -1;
        a.goal = g.width ? nearestCell(mapUnits(w.goalX), mapUnits(w.goalY)) : -1;
        if (a.start < 0 || a.goal < 0) {
            q.paths[owner].clear();
            q.done[owner] = NavResult::Partial;
            continue;
        }
        if (++g.search == 0) {
            std::fill(g.stamp.begin(), g.stamp.end(), 0);
            g.search = 1;
        }
        a.goalX = w.goalX;
        a.goalY = w.goalY;
        a.open.clear();
        g.stamp[a.start] = g.search;
        g.cost[a.start] = 0;
        g.from[a.start] = -1;
        a.open.push_back({estimate(a.start, a.goal), 0, a.start});
        a.closest = a.start;
        a.closestEstimate = estimate(a.start, a.goal);
        a.expanded = 0;
        q.active = owner;
        return true;
    }
    return false;
}

// The active search's path, back from where it ended.
void finish(bool reached)
{
    Searches& q = g_searches;
    const Grid& g = g_grid;
    const Active& a = q.search;
    std::vector<NavPoint>& path = q.paths[q.active];
    path.clear();
    for (int c = a.closest; c >= 0 && c != a.start;) {
        path.push_back({centerX(c % g.width) << FRACBITS, centerY(c / g.width) << FRACBITS});
        const int from = g.from[c];
        if (from >= -1) {
            c = from;
            continue;
        }
        // Arrived in by a teleporter: before it, the point past its line,
        // and before that the cell in front of it.
        const Link& link = g.links[-2 - from];
        path.push_back({link.x, link.y, true});
        c = link.from;
    }
    std::reverse(path.begin(), path.end());
    // A goal off the cells (by a wall, on a ledge): reached only if the
    // last step to it is a straight walk.
    if (reached && !NAV_StraightWalk(centerX(a.goal % g.width) << FRACBITS,
                                     centerY(a.goal / g.width) << FRACBITS, a.goalX, a.goalY))
        reached = false;
    if (reached) {
        if (path.empty())
            path.push_back({a.goalX, a.goalY});
        else
            path.back() = {a.goalX, a.goalY};
    }
    q.done[q.active] = reached ? NavResult::Reached : NavResult::Partial;
    q.active = -1;
}

} // namespace

bool NAV_Prepare()
{
    const Level& level = P_Level();
    std::int64_t sum = 0;
    const int n = std::min(level.vertexes.size(), 64);
    for (int i = 0; i < n; ++i)
        sum = sum * 31 + level.vertexes[i].x + 7 * static_cast<std::int64_t>(level.vertexes[i].y);
    Grid& g = g_grid;
    if (g.episode == G_Session().gameepisode && g.map == G_Session().gamemap &&
        g.lineCount == level.lines.size() && g.sectorCount == level.sectors.size() &&
        g.vertexSum == sum)
        return false;
    g.episode = G_Session().gameepisode;
    g.map = G_Session().gamemap;
    g.lineCount = level.lines.size();
    g.sectorCount = level.sectors.size();
    g.vertexSum = sum;
    forgetSearches();
    build();
    return true;
}

void NAV_Request(int owner, fixed_t x, fixed_t y, fixed_t goalX, fixed_t goalY)
{
    Searches& q = g_searches;
    if (owner < 0 || owner >= kOwners)
        return;
    if (q.active == owner)
        q.active = -1; // (begun again)
    q.wanted[owner] = {true, x, y, goalX, goalY};
    q.done[owner] = NavResult::Pending;
}

void NAV_Cancel(int owner)
{
    Searches& q = g_searches;
    if (owner < 0 || owner >= kOwners)
        return;
    if (q.active == owner)
        q.active = -1;
    q.wanted[owner].queued = false;
    q.done[owner] = NavResult::None;
}

NavResult NAV_Poll(int owner, std::vector<NavPoint>& path)
{
    Searches& q = g_searches;
    if (owner < 0 || owner >= kOwners)
        return NavResult::None;
    const NavResult result = q.done[owner];
    if (result == NavResult::Reached || result == NavResult::Partial) {
        path.swap(q.paths[owner]);
        q.paths[owner].clear();
        q.done[owner] = NavResult::None;
    }
    return result;
}

void NAV_Work(int budget)
{
    Searches& q = g_searches;
    Grid& g = g_grid;
    while (budget > 0) {
        if (q.active < 0 && !beginNext())
            return;
        Active& a = q.search;
        bool finished = false;
        bool reached = false;
        while (budget > 0) {
            if (a.open.empty() || a.expanded >= kMaxExpanded) {
                finished = true;
                break;
            }
            std::pop_heap(a.open.begin(), a.open.end(), std::greater<>());
            const Open o = a.open.back();
            a.open.pop_back();
            if (o.cost != g.cost[o.cell])
                continue; // (a better way there was found since)
            if (o.cell == a.goal) {
                finished = reached = true;
                a.closest = a.goal;
                break;
            }
            ++a.expanded;
            --budget;
            const int left = estimate(o.cell, a.goal);
            if (left < a.closestEstimate) {
                a.closestEstimate = left;
                a.closest = o.cell;
            }
            // (from: the cell before, or -2 - the link taken.)
            auto reach = [&](int to, int step, int from) {
                if (g.flags[to] & kHurts)
                    step *= 6;
                const int cost = o.cost + step;
                if (g.stamp[to] == g.search && g.cost[to] <= cost)
                    return;
                g.stamp[to] = g.search;
                g.cost[to] = cost;
                g.from[to] = from;
                a.open.push_back({cost + estimate(to, a.goal), cost, to});
                std::push_heap(a.open.begin(), a.open.end(), std::greater<>());
            };
            for (int d = 0; d < 8; ++d) {
                int to = 0;
                int wait = 0;
                if (stepOpen(o.cell, d, to, wait))
                    reach(to, (d < 2 || d == 4 || d == 5 ? 10 : 14) + wait, o.cell);
            }
            if (g.flags[o.cell] & kLinked) {
                auto link = std::lower_bound(g.links.begin(), g.links.end(), o.cell,
                                             [](const Link& l, int cell) { return l.from < cell; });
                for (; link != g.links.end() && link->from == o.cell; ++link)
                    if (linkOpen(*link))
                        reach(link->to, link->cost, -2 - static_cast<int>(link - g.links.begin()));
            }
        }
        if (finished)
            finish(reached);
    }
}

bool NAV_StraightWalk(fixed_t x0, fixed_t y0, fixed_t x1, fixed_t y1)
{
    const Grid& g = g_grid;
    if (g.width == 0)
        return false;
    const int ax = mapUnits(x0);
    const int ay = mapUnits(y0);
    const int bx = mapUnits(x1);
    const int by = mapUnits(y1);
    const int length = std::max(std::abs(bx - ax), std::abs(by - ay));
    const int steps = std::max(1, length / (g.cell / 2));
    int previous = cellAt(ax, ay);
    for (int i = 1; i <= steps; ++i) {
        const int here = cellAt(ax + (bx - ax) * i / steps, ay + (by - ay) * i / steps);
        if (here < 0 || g.sector[here] < 0)
            return false;
        if (here == previous || previous < 0) {
            previous = here;
            continue;
        }
        const int dx = here % g.width - previous % g.width;
        const int dy = here / g.width - previous / g.width;
        if (dx < -1 || dx > 1 || dy < -1 || dy > 1)
            return false;
        int d = 0;
        while (kDx[d] != dx || kDy[d] != dy)
            ++d;
        // (The cell left may be one too near a wall to stand in: only the
        // way out of it counts, judged from the cell it leaves to.)
        int to = 0;
        int wait = 0;
        if (g.sector[previous] >= 0 && !stepOpen(previous, d, to, wait))
            return false;
        previous = here;
    }
    return true;
}

int NAV_UseAhead(fixed_t x, fixed_t y, angle_t facing)
{
    if (g_grid.width == 0)
        return -1;
    const Segment reach{mapUnits(x), mapUnits(y),
                        mapUnits(x + FixedMul(USERANGE, finecosine[facing >> ANGLETOFINESHIFT])),
                        mapUnits(y + FixedMul(USERANGE, finesine[facing >> ANGLETOFINESHIFT]))};
    int found = -1;
    forLinesNear(
        std::min(reach.x0, reach.x1), std::min(reach.y0, reach.y1), std::max(reach.x0, reach.x1),
        std::max(reach.y0, reach.y1), [&](int n, const line_t& line) {
            if (found >= 0 || (!usedDoor(line) && !liftSwitch(line)) ||
                !segmentsCross(reach, lineSegment(line)))
                return;
            // (Only from the front, as the game's USE.)
            const Segment s = lineSegment(line);
            if (orient(s.x0, s.y0, s.x1, s.y1, reach.x0, reach.y0) >= 0)
                return;
            const sector_t* moving = nullptr;
            bool blocking = false;
            if (usedDoor(line)) {
                moving = line.backsector;
                blocking = moving && moving->ceilingheight - moving->floorheight < kHeadroom;
            } else {
                // A lift: one of its sectors up, beyond reach.
                for (const sector_t& sector : P_Level().sectors)
                    if (sector.tag == line.tag && line.frontsector &&
                        sector.floorheight - line.frontsector->floorheight > kMaxStep) {
                        moving = &sector;
                        blocking = true;
                        break;
                    }
            }
            // (Not while it moves: USE again would send it back.)
            if (blocking && moving && !moving->specialdata)
                found = n;
        });
    return found;
}

bool NAV_SomeCell(unsigned pick, NavPoint& point)
{
    const Grid& g = g_grid;
    const int cells = g.width * g.height;
    if (cells == 0)
        return false;
    for (int tries = 0; tries < 64; ++tries) {
        const int index = static_cast<int>((pick + static_cast<unsigned>(tries) * 2654435761U) %
                                           static_cast<unsigned>(cells));
        if (g.sector[index] >= 0 && roomIn(index)) {
            point = {centerX(index % g.width) << FRACBITS, centerY(index / g.width) << FRACBITS};
            return true;
        }
    }
    return false;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_searches, g_grid);

} // namespace engine
