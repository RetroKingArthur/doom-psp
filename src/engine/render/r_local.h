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
//	Refresh (R_*) module, global header.
//	All the rendering/drawing stuff is here.
//
//-----------------------------------------------------------------------------

#pragma once
// Binary Angles, sine/cosine/atan lookups.
#include "core/tables.h"

// Screen size related parameters.
#include "core/doomdef.h"

// Include the refresh/render data structs.
#include "render/r_data.h"


//
// Separate header file for each module.
//
#include "render/r_main.h"
#include "render/r_bsp.h"
#include "render/r_segs.h"
#include "render/r_plane.h"
#include "render/r_data.h"
#include "render/r_things.h"
#include "render/r_draw.h"

// __R_LOCAL__
