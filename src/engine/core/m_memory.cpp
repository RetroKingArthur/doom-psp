// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/m_memory.h"

#include "core/z_zone.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>

#if defined(__SANITIZE_ADDRESS__)
#define M_MEMORY_COUNTED 0
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define M_MEMORY_COUNTED 0
#endif
#endif
#ifndef M_MEMORY_COUNTED
#define M_MEMORY_COUNTED 1
#endif

namespace engine {

namespace {

// (Atomic, relaxed: blocks are taken and given on more than one thread, a
// core building the hardware view's scene among them.)
std::atomic<MemOwner> g_owner{MemOwner::Other};
std::array<std::atomic<std::size_t>, static_cast<std::size_t>(MemOwner::Count)> g_bytes{};

#if M_MEMORY_COUNTED
// Before each block: where it was taken from, its size and owner (16
// bytes: the block itself keeps the alignment the heap gives).
struct alignas(16) Header
{
    void* raw;
    std::uint32_t size;
    std::uint8_t owner;
};
static_assert(sizeof(Header) == 16);

void* take(std::size_t size, std::size_t align)
{
    // (Room for the header, then for moving the block up to `step`.)
    const std::size_t step = align > sizeof(Header) ? align : sizeof(Header);
    void* const raw = std::malloc(size + sizeof(Header) + step);
    if (!raw)
        return nullptr;
    auto at = reinterpret_cast<std::uintptr_t>(raw) + sizeof(Header);
    at = (at + step - 1) & ~(static_cast<std::uintptr_t>(step) - 1);
    auto* const header = reinterpret_cast<Header*>(at) - 1;
    header->raw = raw;
    header->size = static_cast<std::uint32_t>(size);
    header->owner = static_cast<std::uint8_t>(g_owner.load(std::memory_order_relaxed));
    g_bytes[header->owner].fetch_add(size, std::memory_order_relaxed);
    return reinterpret_cast<void*>(at);
}

void give(void* p) noexcept
{
    if (!p)
        return;
    const Header* const header = static_cast<const Header*>(p) - 1;
    g_bytes[header->owner].fetch_sub(header->size, std::memory_order_relaxed);
    std::free(header->raw);
}
#endif

const char* const kNames[] = {"other",     "launcher", "game",    "level", "hw geometry",
                              "hw images", "audio",    "network", "play",  "render"};
static_assert(std::size(kNames) == static_cast<std::size_t>(MemOwner::Count));

} // namespace

MemScope::MemScope(MemOwner owner) : saved_(g_owner.load(std::memory_order_relaxed))
{
    g_owner.store(owner, std::memory_order_relaxed);
}

MemScope::~MemScope()
{
    g_owner.store(saved_, std::memory_order_relaxed);
}

std::size_t M_MemoryOf(MemOwner owner)
{
    return g_bytes[static_cast<std::size_t>(owner)].load(std::memory_order_relaxed);
}

void M_LogMemory(const char* when)
{
#if M_MEMORY_COUNTED
    char line[256];
    int at = std::snprintf(line, sizeof line, "memory %s: C++ heap by owner (KiB):", when);
    for (std::size_t i = 0; i < g_bytes.size() && at < static_cast<int>(sizeof line); ++i)
        at += std::snprintf(
            line + at, sizeof line - static_cast<std::size_t>(at), " %s %u", kNames[i],
            static_cast<unsigned>(g_bytes[i].load(std::memory_order_relaxed) / 1024));
    auto& system = platform::system();
    I_Printf("%s; the zone %d KiB; the heap %u KiB in use, its largest free block %u KiB\n", line,
             Z_ZoneSize() / 1024, static_cast<unsigned>(system.heapInUse() / 1024),
             static_cast<unsigned>(system.largestHeapBlock() / 1024));
#else
    (void)when;
#endif
}

} // namespace engine

#if M_MEMORY_COUNTED
// The global operator new and delete, counted (every C++ heap block: the
// standard library's containers too).
void* operator new(std::size_t size)
{
    if (void* p = engine::take(size, alignof(std::max_align_t)))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
    return operator new(size);
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    return engine::take(size, alignof(std::max_align_t));
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return engine::take(size, alignof(std::max_align_t));
}
void* operator new(std::size_t size, std::align_val_t align)
{
    if (void* p = engine::take(size, static_cast<std::size_t>(align)))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size, std::align_val_t align)
{
    return operator new(size, align);
}
void operator delete(void* p) noexcept
{
    engine::give(p);
}
void operator delete[](void* p) noexcept
{
    engine::give(p);
}
void operator delete(void* p, std::size_t) noexcept
{
    engine::give(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
    engine::give(p);
}
void operator delete(void* p, std::align_val_t) noexcept
{
    engine::give(p);
}
void operator delete[](void* p, std::align_val_t) noexcept
{
    engine::give(p);
}
void operator delete(void* p, std::size_t, std::align_val_t) noexcept
{
    engine::give(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept
{
    engine::give(p);
}
void operator delete(void* p, const std::nothrow_t&) noexcept
{
    engine::give(p);
}
void operator delete[](void* p, const std::nothrow_t&) noexcept
{
    engine::give(p);
}
#endif
