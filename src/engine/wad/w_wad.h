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
//	WAD I/O functions.
//
//-----------------------------------------------------------------------------


#pragma once
#include <cstdint>
#include <string>

namespace engine {


//
// On-disk structures (little-endian, packed by construction).
//
struct wadinfo_t
{
    // Should be "IWAD" or "PWAD".
    char identification[4];
    std::int32_t numlumps;
    std::int32_t infotableofs;
};
static_assert(sizeof(wadinfo_t) == 12, "wadinfo_t layout");

struct filelump_t
{
    std::int32_t filepos;
    std::int32_t size;
    char name[8];
};
static_assert(sizeof(filelump_t) == 16, "filelump_t layout");

//
// In-memory lump directory entry.
//
struct lumpinfo_t
{
    char name[8]; // not NUL terminated when 8 chars long
    int source;   // index of the WAD/lump file it lives in
    int position;
    int size;
    int next;      // name hash chain (internal)
    int nameSpace; // LumpNamespace: between which markers it is
};

// Where a lump is: between flat markers (F_START/FF_START to F_END/FF_END),
// sprite markers (S_ or SS_), or anywhere else. Different lumps of one name
// can be in each (Legacy of Rust has a flat and a wall patch both TCMFLRE).
enum LumpNamespace : int
{
    kNsGlobal,
    kNsFlats,
    kNsSprites,
    kNsColormaps, // Boom's custom colormaps (C_START to C_END)
};

extern const lumpinfo_t* const& lumpinfo; // read-only; the WAD module sets it

// Opens each file of a null-terminated list. Later files override earlier
// ones. Plain (non-.wad) files become a single lump named after the file.
void W_InitMultipleFiles(const char* const* filenames);
void W_Reload();

int W_CheckNumForName(const char* name);
int W_GetNumForName(const char* name);
// The last lump of the name in that namespace, or -1.
int W_CheckNumForNameIn(const char* name, LumpNamespace nameSpace);

// How many lumps the loaded WADs have, together (lump numbers 0 up to it).
int W_NumLumps();
// The files loaded (a lump's `source`), in order.
int W_NumSources();
const std::string& W_SourcePath(int source);
int W_LumpLength(int lump);
void W_ReadLump(int lump, void* dest);
// Reads `bytes` of a lump from `offset` (clipped to the lump); returns the
// number read. For a lump's header, without reading (or caching) it all.
int W_ReadLumpPart(int lump, int offset, int bytes, void* dest);

// Lump reads from disk since the program started (performance readouts).
struct WadReadStats
{
    std::uint32_t reads = 0;
    std::uint64_t bytes = 0;
    std::uint64_t micros = 0;
};
const WadReadStats& W_ReadStats();

void* W_CacheLumpNum(int lump, int tag);
void* W_CacheLumpName(const char* name, int tag);

// Typed convenience wrappers.
template <typename T>
inline T* W_CacheLumpNumAs(int lump, int tag)
{
    return static_cast<T*>(W_CacheLumpNum(lump, tag));
}

template <typename T>
inline T* W_CacheLumpNameAs(const char* name, int tag)
{
    return static_cast<T*>(W_CacheLumpName(name, tag));
}

} // namespace engine
