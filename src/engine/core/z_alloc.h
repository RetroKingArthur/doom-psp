// SPDX-License-Identifier: GPL-2.0-or-later
//
// Containers for a level's large tables, in the zone's spare room.
//
// The zone takes 32 MB of a PSP-2000's 52; what a big level leaves unused
// of it (15 MB of it on Legacy of Rust's MAP13) is out of the heap's reach,
// where 3 MB are left for everything else. So large blocks go in the zone,
// as long as it keeps kZoneReserve for the game (things, textures); small
// ones, and those it has no room for, in the heap (std::bad_alloc when
// there is none there either).
//
// A container must be freed before the zone is: a game's variables are
// (PER_GAME, then Z_Shutdown: d_session).
//
#pragma once

#include "core/z_zone.h"

#include <climits>
#include <cstddef>
#include <new>
#include <vector>

namespace engine {

template <typename T>
struct ZoneAllocator
{
    static constexpr std::size_t kLarge = 32 * 1024;
    static constexpr int kZoneReserve = 2 * 1024 * 1024;

    using value_type = T;
    ZoneAllocator() = default;
    template <typename U>
    ZoneAllocator(const ZoneAllocator<U>&)
    {}

    T* allocate(std::size_t n)
    {
        const std::size_t bytes = n * sizeof(T);
        if (bytes >= kLarge && bytes < INT_MAX / 2)
            if (void* p = Z_TryMalloc(static_cast<int>(bytes), kZoneReserve))
                return static_cast<T*>(p);
        return static_cast<T*>(::operator new(bytes));
    }
    void deallocate(T* p, std::size_t)
    {
        if (Z_Contains(p))
            Z_Free(p);
        else
            ::operator delete(p);
    }
    template <typename U>
    bool operator==(const ZoneAllocator<U>&) const
    {
        return true;
    }
    template <typename U>
    bool operator!=(const ZoneAllocator<U>&) const
    {
        return false;
    }
};

template <typename T>
using ZoneVector = std::vector<T, ZoneAllocator<T>>;

} // namespace engine
