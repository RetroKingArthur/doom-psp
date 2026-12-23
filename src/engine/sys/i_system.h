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
//	System specific interface stuff.
//
//-----------------------------------------------------------------------------


#pragma once
#include "core/d_ticcmd.h"
#include "core/d_event.h"

#include <cstdint>

namespace engine {


// System interface used by the engine. Implemented in i_system.cpp on top
// of the platform services (src/platform/Platform.h).

void I_Init();

// Called by startup code to get the zone memory block.
byte* I_ZoneBase(int* size);

// Time in 1/TICRATE second tics since the first call.
int I_GetTime();
// The same, in fixed point: the fraction is how far into the tic it is.
std::int64_t I_GetTimeFixed();

// Yields the CPU briefly while the game waits for the next tic.
void I_Yield();

// Yields the CPU briefly while the game waits for the next tic.


// Called once per rendered frame / per game tic: gathers input events.
void I_StartFrame();
void I_StartTic();

ticcmd_t* I_BaseTiccmd();

// Clean exit: saves configuration and returns to the system menu.
[[noreturn]] void I_Quit();

// Zeroed allocation outside the zone, 64-byte aligned (cache line / DMA).
byte* I_AllocLow(int length);
void I_FreeLow(byte* block);

void I_Tactile(int on, int off, int total);

[[noreturn]] void I_Error(const char* error, ...) __attribute__((format(printf, 1, 2)));

// Console/log output.
void I_Printf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
// Writes out messages the platform holds back (see System::flushLog); for
// quiet moments, such as a level having loaded.
void I_FlushLog();

} // namespace engine
