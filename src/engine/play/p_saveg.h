// SPDX-License-Identifier: GPL-2.0-or-later
//
// Save game serialization.
//
// A SaveArchive is either writing (growing buffer) or reading (bounds
// checked). Every structure is described once by a serialize() function
// used in both directions, so saving and loading cannot drift apart.
// Values are stored explicitly as 32-bit little endian and pointers as
// indices, so the format does not depend on struct layout, padding,
// pointer size or endianness.
//
// From version 9 what follows the description and version is packed
// (zlib) as it is written and unpacked as it is read, a few KiB at a
// time: a big level's save (mostly zeros; Legacy of Rust's MAP13, 1.9 MB
// unpacked) is never whole in memory, which the PSP-1000 has too little
// of.
//
#pragma once

#include "core/doomtype.h"
#include "play/p_level.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

namespace engine {


class SaveArchive
{
public:
    static SaveArchive forSaving();
    // (Version 9 on: data is the packed stream.)
    static SaveArchive forLoading(const byte* data, std::size_t size, int version);
    SaveArchive(SaveArchive&&) noexcept;
    SaveArchive& operator=(SaveArchive&&) noexcept;
    ~SaveArchive();

    // Saving: what is written from here on is packed.
    void pack();
    // Saving: the bytes written (a packed stream ended).
    std::vector<byte> finish();
    // The first `count` bytes a packed stream holds (a save's summary,
    // without loading it); false if it is broken or shorter.
    static bool unpackStart(const byte* data, std::size_t size, byte* out, std::size_t count);

    bool loading() const { return reader_ != nullptr; }

    // The format version being read (saving: the current one). Fields
    // added in a version are skipped when reading an older one.
    static constexpr int kCurrentVersion = 9;
    int version() const { return version_; }
    bool has(int sinceVersion) const { return version_ >= sinceVersion; }

    // Integers, enums and bools as 32-bit little endian.
    template <typename T>
    void operator()(T& value)
    {
        static_assert(std::is_integral_v<T> || std::is_enum_v<T>, "use bytes() or index()");
        if (loading())
            value = static_cast<T>(static_cast<std::int32_t>(read32()));
        else
            write32(static_cast<std::uint32_t>(static_cast<std::int32_t>(value)));
    }

    template <typename T, std::size_t N>
    void operator()(T (&array)[N])
    {
        for (T& v : array)
            (*this)(v);
    }

    // Pointer into an array, stored as an index (-1 for null).
    template <typename T>
    void index(T*& ptr, T* base, int count)
    {
        std::int32_t i = ptr ? static_cast<std::int32_t>(ptr - base) : -1;
        (*this)(i);
        if (loading())
            ptr = checkedIndex(i, count) ? base + i : nullptr;
    }

    // Pointer into one of the level's arrays.
    template <typename T>
    void index(T*& ptr, const LevelArray<T>& array)
    {
        index(ptr, static_cast<T*>(array), array.size());
    }

    void bytes(void* data, std::size_t size);

private:
    SaveArchive();
    struct Zip; // zlib's stream and a few KiB staged
    void put(const byte* data, std::size_t size);
    void get(byte* data, std::size_t size);
    std::uint32_t read32();
    void write32(std::uint32_t v);
    bool checkedIndex(std::int32_t i, int count) const;

    std::vector<byte> buffer_;     // saving
    std::unique_ptr<Zip> zip_;     // packed: past pack(), or a packed stream read
    const byte* reader_ = nullptr; // loading
    std::size_t size_ = 0;
    std::size_t pos_ = 0;
    int version_ = kCurrentVersion;
};

void P_SerializePlayers(SaveArchive& ar);
void P_SerializeWorld(SaveArchive& ar);
void P_SerializeThinkers(SaveArchive& ar); // map objects
void P_SerializeSpecials(SaveArchive& ar); // sector specials

} // namespace engine
