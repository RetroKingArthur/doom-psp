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
//	Simple basic typedefs, isolated here to make it easier
//	 separating modules.
//
//-----------------------------------------------------------------------------


#pragma once
#include <climits>
#include <cstddef>
#include <cstdint>

namespace engine {


// The original C code used an int-sized enum; C++ has a real bool.
// On-disk / on-wire structures must therefore never use `boolean`
// directly -- they use fixed-width integer types instead.
using boolean = bool;
using byte = std::uint8_t;

constexpr char MAXCHAR = CHAR_MAX;
constexpr short MAXSHORT = SHRT_MAX;
constexpr int MAXINT = INT_MAX;
constexpr long MAXLONG = 0x7fffffffL;
constexpr char MINCHAR = CHAR_MIN;
constexpr short MINSHORT = SHRT_MIN;
constexpr int MININT = INT_MIN;
constexpr long MINLONG = -0x7fffffffL - 1;

} // namespace engine
