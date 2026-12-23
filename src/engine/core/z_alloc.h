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

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstring>
#include <new>
#include <type_traits>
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

// A buffer a frame grows as it needs more (the software renderer's planes
// and wall clips: up to a MB on NATIVE), always in the zone: Z_Malloc makes
// room for it as it does for the game (its cache purged, the zone grown,
// its memory savers), where the heap beside it may not have the room in one
// piece (a 32 MB PSP's: 700 KB, std::bad_alloc). A game's: release it
// before the zone goes (PER_GAME_REMADE).
template <typename T>
class ZoneBuffer
{
    static_assert(std::is_trivially_copyable_v<T>);

public:
    ZoneBuffer() = default;
    ZoneBuffer(const ZoneBuffer&) = delete;
    ZoneBuffer& operator=(const ZoneBuffer&) = delete;
    ~ZoneBuffer() { release(); }

    T* data() const { return data_; }
    std::size_t size() const { return size_; }
    // `count` of them, the first `keep` kept (none: the old let go first, so
    // its room is the new one's).
    void resize(std::size_t count, std::size_t keep)
    {
        if (keep == 0)
            release();
        T* const grown =
            static_cast<T*>(Z_Malloc(static_cast<int>(count * sizeof(T)), PU_STATIC, nullptr));
        if (keep)
            std::memcpy(grown, data_, std::min(keep, size_) * sizeof(T));
        release();
        data_ = grown;
        size_ = count;
    }
    void release()
    {
        if (data_ && Z_Contains(data_)) // (not after the zone is gone: the program's end)
            Z_Free(data_);
        data_ = nullptr;
        size_ = 0;
    }

private:
    T* data_ = nullptr;
    std::size_t size_ = 0;
};

} // namespace engine
