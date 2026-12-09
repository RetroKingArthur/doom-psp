// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
// DESCRIPTION:
//	Endianess handling, swapping 16bit and 32bit.
//
//-----------------------------------------------------------------------------


#pragma once
#include <cstdint>
#include <cstring>

namespace engine {


// Endianness handling. WAD data is little endian. On little-endian targets
// (the PSP) these are exact identities that keep the argument's type, as
// the original macros were; on big-endian targets they byte-swap.
constexpr bool kBigEndian = __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__;

template <typename T>
constexpr T SHORT(T x)
{
    if constexpr (kBigEndian) {
        const auto v = static_cast<std::uint16_t>(x);
        return static_cast<T>(static_cast<std::int16_t>((v >> 8) | (v << 8)));
    } else
        return x;
}

template <typename T>
constexpr T LONG(T x)
{
    if constexpr (kBigEndian) {
        const auto v = static_cast<std::uint32_t>(x);
        return static_cast<T>(static_cast<std::int32_t>((v >> 24) | ((v >> 8) & 0xff00) |
                                                        ((v << 8) & 0xff0000) | (v << 24)));
    } else
        return x;
}

// Reads a little-endian 32-bit value from (possibly unaligned) lump data.
inline std::int32_t M_ReadInt32(const void* data)
{
    std::int32_t value;
    std::memcpy(&value, data, sizeof(value));
    return LONG(value);
}

} // namespace engine
