// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the hardware renderer's files share. They are one renderer's parts
// (r_hw.cpp is the whole of it, behind ViewRenderer):
//   hw_key       the palette index that is see-through, over the scene
//   hw_images    the textures, flats and sprites, as the hardware takes them
//   hw_geometry  a level's floors, ceilings and wall corners, as polygons
//   hw_geocache  those kept on the Memory Stick
//   hw_sky       which skies a level and a view show, and drawing them
//   hw_scene     a frame's scene: what is in view, lit and drawn
// Nothing outside render/hw and r_hw.cpp includes these headers.
//
#pragma once

#include "core/doomtype.h"
#include "core/m_fixed.h"
#include "game/m_settings.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace engine::hw {

using platform::Blend3D;
using platform::Texture3D;
using platform::Vertex3D;

inline float toFloat(fixed_t v)
{
    return static_cast<float>(v) / FRACUNIT;
}

inline int nextPowerOfTwo(int v)
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

// HW TEST setting (video_hw_test): diagnostics for problems seen only on
// real hardware, each switching one suspect off.
enum class HwTest
{
    Off,
    FineFloors,   // floors and ceilings in 64-unit tiles
    PlainFloors,  // floors and ceilings untextured (no texture coordinates)
    NoOcclusion,  // hidden-surface culling off
    NoDraw,       // the scene is built but not sent (measures the CPU side)
    NoSkyMask,    // sky floors and ceilings not drawn (they only write depth)
    GeAfter,      // the hardware draws only once the scene is recorded
    Profile,      // the renderer times its stages (perf hw log line)
    NoVram,       // textures drawn from main memory, none kept in video memory
    CoarseFloors, // floors and ceilings in 512-unit tiles (long walls too)
    Sample,       // where the time goes, sampled (perf sample log line)
    Counters,     // the CPU's counters: cycles, memory stalls, cache misses
};

inline HwTest hwTest()
{
    return static_cast<HwTest>(std::clamp(M_HwTest(), 0, static_cast<int>(HwTest::Counters)));
}

// A digest (FNV-1a) of what it is given.
class Fnv
{
public:
    void add(const void* data, std::size_t bytes)
    {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < bytes; ++i)
            hash_ = (hash_ ^ p[i]) * 0x100000001b3ull;
    }
    void add(std::int64_t value) { add(&value, sizeof value); }
    std::uint64_t value() const { return hash_; }

private:
    std::uint64_t hash_ = 0xcbf29ce484222325ull;
};

} // namespace engine::hw
