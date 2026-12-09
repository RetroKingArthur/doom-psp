// SPDX-License-Identifier: GPL-2.0-or-later
//
// SHA-1, as Chocolate Doom's network protocol uses it: the WAD and
// DeHackEd checksums players compare before a game (their sha1.c's
// SHA1_UpdateInt32 and SHA1_UpdateString included, byte for byte).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace engine {

using Sha1Digest = std::array<std::uint8_t, 20>;

class Sha1
{
public:
    void update(const void* data, std::size_t size);
    // Four bytes, most significant first (Chocolate's SHA1_UpdateInt32).
    void updateInt32(std::uint32_t value);
    // The characters and the terminating NUL (SHA1_UpdateString).
    void updateString(const std::string& text);
    // The digest; the hash cannot be updated after.
    Sha1Digest finish();

    static Sha1Digest of(const void* data, std::size_t size);

private:
    void block(const std::uint8_t* data);

    std::uint32_t h_[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    std::uint8_t buffer_[64] = {};
    std::size_t buffered_ = 0;
    std::uint64_t length_ = 0; // bytes hashed
};

} // namespace engine
