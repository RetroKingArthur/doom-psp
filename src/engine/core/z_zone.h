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
//      Zone Memory Allocation, perhaps NeXT ObjectiveC inspired.
//	Remark: this was the only stuff that, according
//	 to John Carmack, might have been useful for
//	 Quake.
//
//---------------------------------------------------------------------


#pragma once
#include <cstddef>
#include <cstdio>
#include "core/doomtype.h"
#include "sys/i_system.h"

namespace engine {


//
// ZONE MEMORY
// PU - purge tags.
// Tags < 100 are not overwritten until freed.
constexpr auto PU_STATIC = 1;   // static entire execution time
constexpr auto PU_SOUND = 2;    // static while playing
constexpr auto PU_MUSIC = 3;    // static while playing
constexpr auto PU_DAVE = 4;     // anything else Dave wants static
constexpr auto PU_LEVEL = 50;   // static until level exited
constexpr auto PU_LEVSPEC = 51; // a special thinker in a level
// Tags >= 100 are purgable whenever needed.
constexpr auto PU_PURGELEVEL = 100;
constexpr auto PU_CACHE = 101;


void Z_Init();
void Z_Shutdown(); // the zone given back (its blocks with it)
int Z_ZoneSize();  // bytes, for deciding how much to keep cached
// Bytes a new block could have: free and purgeable (cached), anywhere in
// the zone (not one piece).
int Z_FreeMemory();
void* Z_Malloc(int size, int tag, void* ptr);
// The cached blocks Z_Malloc has purged for room since the zone was made
// (read again from the WAD when next wanted: during play, a stall).
struct ZonePurges
{
    unsigned blocks = 0;
    unsigned long long bytes = 0;
};
const ZonePurges& Z_Purges();
// A PU_STATIC block, or null: only if the zone has it in one piece and
// `reserve` bytes are left to the game after it. (Walks the zone's blocks:
// for large ones.) And whether a pointer is into the zone.
void* Z_TryMalloc(int size, int reserve);
// What the zone holds now, by kind, in the log (`when`: "before a level").
void Z_LogUse(const char* when);
bool Z_Contains(const void* ptr);
// When the zone is full, before the game is left (D_OutOfMemory): it grows
// into the heap's spare room first (regions of its own), then each relief
// added here is tried in turn, by `order`, the allocation again after each
// that did something. A relief: false, nothing it could do (now).
void Z_AddRelief(int order, bool (*relief)());
// The zone has grown into the heap (its regions' bytes: 0, not); and the
// regions with nothing kept in them given back to it (as a level starts:
// the next one's grows again if it needs to).
int Z_GrownBy();
void Z_GiveBackGrown();
void Z_Free(void* ptr);
void Z_FreeTags(int lowtag, int hightag);


void Z_CheckHeap();
void Z_ChangeTag2(void* ptr, int tag);
// A block's tag (PU_STATIC... PU_CACHE).
int Z_Tag(const void* ptr);


// Aligned so the header size, and therefore every block's data, keeps the
// strictest alignment (8-byte pointers on 64-bit hosts).
struct alignas(std::max_align_t) memblock_t
{
    int size;    // including the header and possibly tiny fragments
    void** user; // nullptr if a free block
    int tag;     // purgelevel
    int id;      // should be ZONEID
    struct memblock_t* next;
    struct memblock_t* prev;
};

//
// This is used to get the local FILE:LINE info from CPP
// prior to really call the function in question.
//
constexpr int ZONEID = 0x1d4a11;


inline void Z_ChangeTagChecked(void* ptr, int tag, const char* file, int line)
{
    const auto* block =
        reinterpret_cast<const memblock_t*>(static_cast<byte*>(ptr) - sizeof(memblock_t));
    if (block->id != ZONEID)
        I_Error("Z_CT at %s:%i", file, line);
    Z_ChangeTag2(ptr, tag);
}

#define Z_ChangeTag(p, t) Z_ChangeTagChecked((p), (t), __FILE__, __LINE__)

//
// Typed allocation. Prefer these over raw Z_Malloc: the element type
// determines the size, so the two cannot disagree. `user`, when given, is
// the owner pointer the zone sets now and clears if it purges the block;
// it must have the allocated type.
//
template <typename T>
inline T* Z_New(int tag, T** user = nullptr)
{
    return static_cast<T*>(Z_Malloc(static_cast<int>(sizeof(T)), tag, static_cast<void*>(user)));
}

template <typename T>
inline T* Z_NewArray(std::size_t count, int tag, T** user = nullptr)
{
    return static_cast<T*>(
        Z_Malloc(static_cast<int>(sizeof(T) * count), tag, static_cast<void*>(user)));
}

} // namespace engine
