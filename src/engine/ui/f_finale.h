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
//
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/doomtype.h"
#include "core/d_event.h"

namespace engine {

//
// FINALE
//

// Called by main loop.
boolean F_Responder(event_t* ev);

// Called by main loop.
void F_Ticker();

// Called by main loop.
void F_Drawer();


void F_StartFinale();

} // namespace engine
