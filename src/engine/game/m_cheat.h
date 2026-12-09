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
//	Cheat code checking.
//
//-----------------------------------------------------------------------------


#pragma once

namespace engine {

//
// CHEAT SEQUENCE PACKAGE
//

// Bit permutation used to obscure the cheat strings.
constexpr int SCRAMBLE(int a)
{
    return ((a & 1) << 7) + ((a & 2) << 5) + (a & 4) + ((a & 8) << 1) + ((a & 16) >> 1) + (a & 32) +
           ((a & 64) >> 5) + ((a & 128) >> 7);
}

struct cheatseq_t
{
    unsigned char* sequence;
    unsigned char* p;
};

int cht_CheckCheat(cheatseq_t* cht, char key);


void cht_GetParam(cheatseq_t* cht, char* buffer);

} // namespace engine
