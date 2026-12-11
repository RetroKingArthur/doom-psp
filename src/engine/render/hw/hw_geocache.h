// SPDX-License-Identifier: GPL-2.0-or-later
//
// Geometry cache
//
// The biggest maps take seconds to build on the PSP (Legacy of Rust's
// MAP13: eight). Their geometry is kept in the game's cache on the Memory
// Stick (game/d_cache: CACHE/<game>/<key>.GEO), keyed by the level data it
// is built from and kGeometryVersion, and read back the next time.
// (tools/regress.sh hardware compares a level's geometry built and read
// back from the cache.)
//
#pragma once

#include "render/hw/hw_geometry.h"

#include <cstdint>
#include <string>

namespace engine::hw {

// What the geometry is built from: the level's vertexes, segs, subsectors
// and nodes, the grid, and the version of the code that builds it.
std::uint64_t geometryKey();

// The level's geometry from the game's cache (d_cache: read straight into
// the arrays); false when it is not there, or not this level's, or damaged.
bool readCachedGeometry(std::uint64_t key);
// Keeps it there.
bool writeCachedGeometry(std::uint64_t key);

// A digest of the geometry (-geomhash: the cached and the built compared).
std::uint32_t geometryDigest();

// How many of a game's levels have theirs kept (R_KeptLevels).
int keptGeometries(const std::string& game);

} // namespace engine::hw
