// SPDX-License-Identifier: GPL-2.0-or-later
//
// SHA-256 (FIPS 180-4): UPDATE's check of a release downloaded against the
// digest GitHub publishes for it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace engine {

using Sha256Digest = std::array<std::uint8_t, 32>;

class Sha256
{
public:
    void update(const void* data, std::size_t size);
    // The digest; the hash cannot be updated after.
    Sha256Digest finish();

    static Sha256Digest of(const void* data, std::size_t size);
    // As 64 lower-case hex digits.
    static std::string hex(const Sha256Digest& digest);

private:
    void block(const std::uint8_t* data);

    std::uint32_t h_[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                           0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::uint8_t buffer_[64] = {};
    std::size_t buffered_ = 0;
    std::uint64_t length_ = 0; // bytes hashed
};

} // namespace engine
