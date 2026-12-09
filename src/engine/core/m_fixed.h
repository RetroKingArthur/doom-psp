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
//	Fixed point arithemtics, implementation.
//
//-----------------------------------------------------------------------------


#pragma once
//
// Fixed point, 32bit as 16.16.
//
#include <cstdint>
#include "core/doomtype.h"

namespace engine {


//
// Fixed point, 32bit as 16.16.
//
constexpr int FRACBITS = 16;
constexpr int FRACUNIT = 1 << FRACBITS;

// Plain int (not std::int32_t, which is `long` on the PSP toolchain): the
// engine freely mixes fixed_t and int in tables and pointers.
using fixed_t = int;
static_assert(sizeof(fixed_t) == 4, "fixed_t must be 32 bits");

constexpr fixed_t FixedMul(fixed_t a, fixed_t b)
{
    return static_cast<fixed_t>((static_cast<std::int64_t>(a) * b) >> FRACBITS);
}

// (u1:u0) / v for a 64-bit dividend whose quotient fits in 32 bits
// (u1 < v), with two 32-bit hardware divides (Hacker's Delight, divlu).
// The PSP's CPU only divides 32 by 32 bits; a plain 64-bit division calls
// libgcc's general __divdi3, which does the same two divides plus sign,
// size and normalisation work around them.
constexpr std::uint32_t DivideU64By32(std::uint32_t u1, std::uint32_t u0, std::uint32_t v)
{
    constexpr std::uint32_t b = 0x10000; // one 16-bit digit
    const int s = __builtin_clz(v);      // v != 0: normalise so its top bit is set
    v <<= s;
    const std::uint32_t vn1 = v >> 16;
    const std::uint32_t vn0 = v & 0xffff;
    const std::uint32_t un32 = s ? (u1 << s) | (u0 >> (32 - s)) : u1;
    const std::uint32_t un10 = u0 << s;
    const std::uint32_t un1 = un10 >> 16;
    const std::uint32_t un0 = un10 & 0xffff;

    std::uint32_t q1 = un32 / vn1;
    std::uint32_t rhat = un32 - q1 * vn1;
    while (q1 >= b || q1 * vn0 > b * rhat + un1) {
        --q1;
        rhat += vn1;
        if (rhat >= b)
            break;
    }
    const std::uint32_t un21 = un32 * b + un1 - q1 * v;
    std::uint32_t q0 = un21 / vn1;
    rhat = un21 - q0 * vn1;
    while (q0 >= b || q0 * vn0 > b * rhat + un0) {
        --q0;
        rhat += vn1;
        if (rhat >= b)
            break;
    }
    return q1 * b + q0;
}

// Unchecked division: (a << 16) / b, truncated toward zero and wrapped to 32
// bits, exactly as the 64-bit expression in the fallback. Integer-only: the
// PSP FPU is single precision, so the original double based implementation
// would go through soft-float emulation.
constexpr fixed_t FixedDiv2(fixed_t a, fixed_t b)
{
    const std::uint32_t ua =
        a < 0 ? 0u - static_cast<std::uint32_t>(a) : static_cast<std::uint32_t>(a);
    const std::uint32_t ub =
        b < 0 ? 0u - static_cast<std::uint32_t>(b) : static_cast<std::uint32_t>(b);
    // |a| << 16 as (high:low); the quotient fits in 32 bits when high < |b|,
    // always the case through FixedDiv.
    const std::uint32_t high = ua >> 16;
    if (b != 0 && high < ub) {
        const std::int64_t q = DivideU64By32(high, ua << 16, ub);
        return static_cast<fixed_t>((a ^ b) < 0 ? -q : q);
    }
    // Multiply rather than shift: left-shifting a negative value is UB before C++20.
    return static_cast<fixed_t>((static_cast<std::int64_t>(a) * FRACUNIT) / b);
}

constexpr fixed_t FixedDiv(fixed_t a, fixed_t b)
{
    // Same overflow guard as vanilla: saturate instead of overflowing.
    const std::uint32_t ua =
        a < 0 ? 0u - static_cast<std::uint32_t>(a) : static_cast<std::uint32_t>(a);
    const std::uint32_t ub =
        b < 0 ? 0u - static_cast<std::uint32_t>(b) : static_cast<std::uint32_t>(b);
    if ((ua >> 14) >= ub)
        return (a ^ b) < 0 ? MININT : MAXINT;
    return FixedDiv2(a, b);
}

} // namespace engine
