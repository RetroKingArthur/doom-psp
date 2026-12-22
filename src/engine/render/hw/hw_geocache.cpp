// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/hw/hw_geocache.h"

#include "game/d_cache.h"
#include "game/g_mapinfo.h"
#include "game/g_session.h"
#include "play/p_play.h"
#include "render/r_local.h"
#include "sys/i_system.h"

#include <type_traits>

namespace engine::hw {

namespace {

constexpr std::uint32_t kCacheMagic = 0x4d4f4547; // "GEOM"
constexpr std::uint32_t kCacheVersion = 2;
// The kept geometry's version: RAISE IT (any other value) whenever what is
// kept changes, its layout or how it is built, here or elsewhere; an
// older build's files are then deleted (d_cache), not read. tools/cachetest.sh
// (verify) fails until it is raised and the new geometry blessed
// (tests/cache/golden.txt).
constexpr std::uint64_t kGeometryVersion = 0x884ac22c0d6823caULL;

static_assert(std::is_trivially_copyable_v<Point> && std::is_trivially_copyable_v<Piece> &&
              std::is_trivially_copyable_v<SubsectorGeometry> &&
              std::is_trivially_copyable_v<NodeBox>);

struct CacheHeader
{
    std::uint32_t magic = kCacheMagic;
    std::uint32_t version = kCacheVersion;
    std::uint64_t key = 0;
    std::uint32_t points = 0, pieces = 0, subsectors = 0, segPoints = 0, segPointFirst = 0,
                  nodeBoxes = 0;
};

template <typename T>
bool readArray(CacheReader& in, ZoneVector<T>& out, std::uint32_t count)
{
    out.resize(count);
    return in.read(out.data(), out.size() * sizeof(T));
}

template <typename T>
void writeArray(CacheWriter& out, const ZoneVector<T>& v)
{
    out.write(v.data(), v.size() * sizeof(T));
}

// What a level's kept geometry is (its label: DC_Label), and the version of
// the code that makes it (an older build's is deleted).
std::string geometryLabel()
{
    return DC_Label("GEO", G_MapName(G_Session().gameepisode, G_Session().gamemap));
}
[[maybe_unused]] const bool g_geometryKind = DC_RegisterKind("GEO", kGeometryVersion);


} // namespace

std::uint64_t geometryKey()
{
    Fnv h;
    h.add(kCacheVersion);
    h.add(kGeometryVersion);
    h.add(static_cast<std::int64_t>(g_grid));
    const auto& level = P_Level();
    h.add(level.vertexes.size());
    for (const vertex_t& v : level.vertexes) {
        h.add(v.x);
        h.add(v.y);
    }
    h.add(level.segs.size());
    for (const seg_t& seg : level.segs) {
        h.add(seg.v1->x);
        h.add(seg.v1->y);
        h.add(seg.v2->x);
        h.add(seg.v2->y);
    }
    h.add(level.subsectors.size());
    for (const subsector_t& sub : level.subsectors) {
        h.add(sub.firstline);
        h.add(sub.numlines);
    }
    h.add(level.nodes.size());
    // (Each node as its bytes were when the boxes were fixed point: the
    // same key, so the caches already made stay good.)
    for (int i = 0; i < level.nodes.size(); ++i) {
        const node_t& node = level.nodes[i];
        const fixed_t line[4] = {node.x, node.y, node.dx, node.dy};
        h.add(line, sizeof line);
        for (int side = 0; side < 2; ++side) {
            fixed_t box[4];
            P_NodeBox(i, side, box);
            h.add(box, sizeof box);
        }
        h.add(node.children, sizeof node.children);
    }
    return h.value();
}


bool readCachedGeometry(std::uint64_t key)
{
    CacheReader in;
    if (!in.open(key, "GEO", geometryLabel()))
        return false;
    CacheHeader header;
    const auto& level = P_Level();
    if (!in.read(&header, sizeof header) || header.magic != kCacheMagic ||
        header.version != kCacheVersion || header.key != key ||
        header.subsectors != static_cast<std::uint32_t>(level.subsectors.size()) ||
        header.segPointFirst != static_cast<std::uint32_t>(level.segs.size()) + 1 ||
        header.nodeBoxes != static_cast<std::uint32_t>(level.nodes.size()) * 2) {
        in.close(false);
        return false;
    }
    const std::size_t expected =
        header.points * sizeof(Point) + header.pieces * sizeof(Piece) +
        header.subsectors * sizeof(SubsectorGeometry) + header.segPoints * sizeof(Point) +
        header.segPointFirst * sizeof(int) + header.nodeBoxes * sizeof(NodeBox);
    bool ok = in.left() == expected && readArray(in, g_points, header.points) &&
              readArray(in, g_pieces, header.pieces) &&
              readArray(in, g_subsectorGeometry, header.subsectors) &&
              readArray(in, g_segPoints, header.segPoints) &&
              readArray(in, g_segPointFirst, header.segPointFirst) &&
              readArray(in, g_nodeBoxes, header.nodeBoxes);
    // Everything the renderer indexes with, in range.
    for (std::size_t i = 0; ok && i < g_pieces.size(); ++i)
        ok = g_pieces[i].first >= 0 && g_pieces[i].count >= 0 &&
             g_pieces[i].first + std::int64_t{g_pieces[i].count} <=
                 static_cast<std::int64_t>(g_points.size());
    for (std::size_t i = 0; ok && i < g_subsectorGeometry.size(); ++i)
        ok = g_subsectorGeometry[i].firstPiece >= 0 && g_subsectorGeometry[i].pieceCount >= 0 &&
             g_subsectorGeometry[i].firstPiece + std::int64_t{g_subsectorGeometry[i].pieceCount} <=
                 static_cast<std::int64_t>(g_pieces.size());
    for (std::size_t i = 0; ok && i < g_segPointFirst.size(); ++i)
        ok = g_segPointFirst[i] >= (i ? g_segPointFirst[i - 1] : 0) &&
             g_segPointFirst[i] <= static_cast<int>(g_segPoints.size());
    in.close(ok);
    if (!ok) {
        g_points.clear();
        g_pieces.clear();
        g_subsectorGeometry.assign(level.subsectors.size(), {});
        g_segPoints.clear();
        g_segPointFirst.clear();
        g_nodeBoxes.clear();
        I_Printf("hw: the cached geometry is damaged: built again\n");
    }
    return ok;
}

// (In the background: the arrays stay as they are until the next level's
// releaseGeometry, which waits for the write first.)
bool writeCachedGeometry(std::uint64_t key)
{
    CacheWriter out;
    if (!out.open(key, "GEO", geometryLabel(), true))
        return false;
    CacheHeader header;
    header.key = key;
    header.points = static_cast<std::uint32_t>(g_points.size());
    header.pieces = static_cast<std::uint32_t>(g_pieces.size());
    header.subsectors = static_cast<std::uint32_t>(g_subsectorGeometry.size());
    header.segPoints = static_cast<std::uint32_t>(g_segPoints.size());
    header.segPointFirst = static_cast<std::uint32_t>(g_segPointFirst.size());
    header.nodeBoxes = static_cast<std::uint32_t>(g_nodeBoxes.size());
    out.write(&header, sizeof header);
    writeArray(out, g_points);
    writeArray(out, g_pieces);
    writeArray(out, g_subsectorGeometry);
    writeArray(out, g_segPoints);
    writeArray(out, g_segPointFirst);
    writeArray(out, g_nodeBoxes);
    return out.close();
}

std::uint32_t geometryDigest()
{
    Fnv h;
    h.add(g_points.data(), g_points.size() * sizeof(Point));
    h.add(g_pieces.data(), g_pieces.size() * sizeof(Piece));
    h.add(g_subsectorGeometry.data(), g_subsectorGeometry.size() * sizeof(SubsectorGeometry));
    h.add(g_segPoints.data(), g_segPoints.size() * sizeof(Point));
    h.add(g_segPointFirst.data(), g_segPointFirst.size() * sizeof(int));
    h.add(g_nodeBoxes.data(), g_nodeBoxes.size() * sizeof(NodeBox));
    return static_cast<std::uint32_t>(h.value() ^ (h.value() >> 32));
}

int keptGeometries(const std::string& game)
{
    return DC_CountKept(game, "GEO");
}

} // namespace engine::hw
