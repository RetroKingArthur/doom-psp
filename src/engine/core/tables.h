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
//	Lookup tables.
//	Do not try to look them up :-).
//	In the order of appearance:
//
//	int finetangent[4096]	- Tangens LUT.
//	 Should work with BAM fairly well (12 of 16bit,
//      effectively, by shifting).
//
//	int finesine[10240]		- Sine lookup.
//	 Guess what, serves as cosine, too.
//	 Remarkable thing is, how to use BAMs with this?
//
//	int tantoangle[2049]	- ArcTan LUT,
//	  maps tan(angle) to angle fast. Gotta search.
//
//-----------------------------------------------------------------------------


#pragma once
#include <cmath>


#include "core/m_fixed.h"

namespace engine {


constexpr auto FINEANGLES = 8192;
constexpr auto FINEMASK = (FINEANGLES - 1);


// 0x100000000 to 0x2000
constexpr auto ANGLETOFINESHIFT = 19;

// Effective size is 10240.
extern const fixed_t finesine[5 * FINEANGLES / 4];

// Re-use data, is just PI/2 pahse shift.
extern const fixed_t* const finecosine;


// Effective size is 4096.
extern const fixed_t finetangent[FINEANGLES / 2];

// Binary Angle Measument, BAM.
constexpr auto ANG45 = 0x20000000;
constexpr auto ANG90 = 0x40000000;
constexpr auto ANG180 = 0x80000000;
constexpr auto ANG270 = 0xc0000000;


constexpr auto SLOPERANGE = 2048;
constexpr auto SLOPEBITS = 11;
constexpr auto DBITS = (FRACBITS - SLOPEBITS);

using angle_t = unsigned;


// Effective size is 2049;
// The +1 size is to handle the case when x==y
//  without additional checking.
extern const angle_t tantoangle[SLOPERANGE + 1];


// Utility function,
//  called by R_PointToAngle.
int SlopeDiv(unsigned num, unsigned den);

} // namespace engine
