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
// $Log:$
//
// DESCRIPTION:
//	Zone Memory Allocation. Neat.
//
//-----------------------------------------------------------------------------

#include <algorithm>
#include <cstdint>
#include <cstring>
#include "core/z_zone.h"
#include "game/d_session.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "core/doomdef.h"

namespace engine {


// File-private functions used before their definition.


//
// ZONE MEMORY ALLOCATION
//
// There is never any space between memblocks,
//  and there will never be two contiguous free memblocks.
// The rover can be left pointing at a non-empty block.
//
// It is of no value to free a cachable block,
//  because it will get overwritten automatically if needed.
//


struct memzone_t
{
    // total bytes malloced, including header
    int size;

    // start / end cap for linked list
    memblock_t blocklist;

    memblock_t* rover;
};


static memzone_t* mainzone;
static ZonePurges g_purges;

// What Z_FreeMemory answers: the bytes of every free or purgeable block,
// kept up to date as blocks change, so asking is instant. (Walking the
// blocks each time cost the hardware renderer ~80 ms an image on the PSP
// with a big mod: 22 s a level for Crispy n Brutal's sprites.)
static int g_takeable = 0;

static bool takeable(const memblock_t* b)
{
    return !b->user || b->tag >= PU_PURGELEVEL;
}

// Each block is a memblock_t header immediately followed by its data.
static memblock_t* blockOf(void* data)
{
    return reinterpret_cast<memblock_t*>(static_cast<byte*>(data) - sizeof(memblock_t));
}

static void* dataOf(memblock_t* block)
{
    return reinterpret_cast<byte*>(block) + sizeof(memblock_t);
}

// The block header `offset` bytes after `base`.
static memblock_t* blockAt(void* base, std::size_t offset)
{
    return reinterpret_cast<memblock_t*>(static_cast<byte*>(base) + offset);
}

//
// Z_Init
//
int Z_ZoneSize()
{
    return mainzone ? mainzone->size : 0;
}

const ZonePurges& Z_Purges()
{
    return g_purges;
}

void Z_Init()
{
    memblock_t* block;
    int size;

    mainzone = reinterpret_cast<memzone_t*>(I_ZoneBase(&size));
    // Nothing of another game's, or the launcher's, in what a game reads
    // before it writes it (the original games do, here and there).
    std::memset(static_cast<void*>(mainzone), 0, static_cast<std::size_t>(size));
    mainzone->size = size;

    // set the entire zone to one free block
    mainzone->blocklist.next = mainzone->blocklist.prev = block =
        blockAt(mainzone, sizeof(memzone_t));

    mainzone->blocklist.user = reinterpret_cast<void**>(mainzone);
    mainzone->blocklist.tag = PU_STATIC;
    mainzone->rover = block;

    block->prev = block->next = &mainzone->blocklist;

    // nullptr indicates a free block.
    block->user = nullptr;

    block->size = mainzone->size - sizeof(memzone_t);
    g_takeable = block->size;
}


void Z_Shutdown()
{
    if (mainzone)
        platform::system().freeZone(mainzone);
    mainzone = nullptr;
    g_takeable = 0;
}


//
// Z_Free
//
void Z_Free(void* ptr)
{
    memblock_t* block;
    memblock_t* other;

    block = blockOf(ptr);

    if (block->id != ZONEID)
        I_Error("Z_Free: freed a pointer without ZONEID");

    if (reinterpret_cast<std::uintptr_t>(block->user) > 0x100) {
        // smaller values are not pointers
        // Note: OS-dependend?

        // clear the user's mark
        *block->user = nullptr;
    }

    if (!takeable(block))
        g_takeable += block->size;

    // mark as free
    block->user = nullptr;
    block->tag = 0;
    block->id = 0;

    other = block->prev;

    if (!other->user) {
        // merge with previous free block
        other->size += block->size;
        other->next = block->next;
        other->next->prev = other;

        if (block == mainzone->rover)
            mainzone->rover = other;

        block = other;
    }

    other = block->next;
    if (!other->user) {
        // merge the next free block onto the end
        block->size += other->size;
        block->next = other->next;
        block->next->prev = block;

        if (other == mainzone->rover)
            mainzone->rover = block;
    }
}


int Z_FreeMemory()
{
    return g_takeable;
}

// What the zone holds, in the log (a failed allocation; a level about to
// load: Z_LogUse): KiB kept for good, for the level, for sounds and music,
// cached (purgeable) and free, and the largest run a new block could take
// (free and purgeable).
static void Z_Report(int wanted, const char* when = nullptr)
{
    int statics = 0, level = 0, audio = 0, cached = 0, unused = 0, run = 0, largest = 0;
    for (memblock_t* b = mainzone->blocklist.next; b != &mainzone->blocklist; b = b->next) {
        const bool takeable = !b->user || b->tag >= PU_PURGELEVEL;
        run = takeable ? run + b->size : 0;
        largest = std::max(largest, run);
        if (!b->user)
            unused += b->size;
        else if (b->tag >= PU_PURGELEVEL)
            cached += b->size;
        else if (b->tag >= PU_LEVEL)
            level += b->size;
        else if (b->tag == PU_SOUND || b->tag == PU_MUSIC)
            audio += b->size;
        else
            statics += b->size;
    }
    if (when) {
        I_Printf("zone %s: static %d, level %d, sound and music %d, cached %d, free %d KiB of "
                 "%d; the largest run %d KiB\n",
                 when, statics / 1024, level / 1024, audio / 1024, cached / 1024, unused / 1024,
                 mainzone->size / 1024, largest / 1024);
        return;
    }
    I_Printf("Z_Malloc: %d KiB wanted of a %d KiB zone: static %d, level %d, sound and music "
             "%d, cached %d, free %d KiB; the largest run %d KiB\n",
             wanted / 1024, mainzone->size / 1024, statics / 1024, level / 1024, audio / 1024,
             cached / 1024, unused / 1024, largest / 1024);
}

void Z_LogUse(const char* when)
{
    if (mainzone)
        Z_Report(0, when);
}

//
// Z_Malloc
// You can pass a nullptr user if the tag is < PU_PURGELEVEL.
//
constexpr auto MINFRAGMENT = 64;


// The first block of a run of free and purgeable blocks, from the zone's
// start, `bytes` long (headers counted), or null: none.
static memblock_t* runFor(int bytes)
{
    int run = 0;
    memblock_t* first = nullptr; // (the run's)
    for (memblock_t* b = mainzone->blocklist.next; b != &mainzone->blocklist; b = b->next) {
        if (!takeable(b)) {
            run = 0;
            continue;
        }
        if (run == 0)
            first = b;
        run += b->size;
        if (run >= bytes)
            return first;
    }
    return nullptr;
}

// Kept past a level (PU_STATIC, PU_SOUND, PU_MUSIC: tags under
// PU_LEVEL): taken from the zone's end, the tail of its last free block
// that holds it, so that the levels' fill it from the start in one run. One
// made in the middle (a status bar's picture read while a level is played)
// stayed when the level went, splitting the room the next found: Legacy of
// Rust's MAP13 on 32 MB, loaded again after a death, ran out. Null: none
// at the end holds it (Z_Malloc's look then, as before).
static memblock_t* tailFor(int size)
{
    for (memblock_t* b = mainzone->blocklist.prev; b != &mainzone->blocklist; b = b->prev) {
        if (b->user || b->size < size)
            continue;
        const int extra = b->size - size;
        if (extra <= MINFRAGMENT)
            return b;
        memblock_t* const tail = blockAt(b, static_cast<std::size_t>(extra));
        tail->size = size;
        tail->user = nullptr;
        tail->tag = 0;
        tail->prev = b;
        tail->next = b->next;
        tail->next->prev = tail;
        b->next = tail;
        b->size = extra;
        return tail;
    }
    return nullptr;
}

// The block found for Z_Malloc made its: its owner told, its tag, the
// free memory counted, the rover past it (a level's: not one at the end).
static void* takeBlock(memblock_t* base, int tag, void* user)
{
    if (user) {
        // mark as an in use block
        base->user = static_cast<void**>(user);
        *static_cast<void**>(user) = dataOf(base);
    } else {
        if (tag >= PU_PURGELEVEL)
            I_Error("Z_Malloc: an owner is required for purgable blocks");

        // mark as in use, but unowned
        base->user = reinterpret_cast<void**>(2);
    }
    base->tag = tag;
    // (A free block until now, counted; a purgeable one still is.)
    if (!takeable(base))
        g_takeable -= base->size;

    // next allocation will start looking here
    if (tag >= PU_LEVEL)
        mainzone->rover = base->next;

    base->id = ZONEID;

    return dataOf(base);
}

void* Z_Malloc(int size, int tag, void* user)
{
    int extra;
    memblock_t* start;
    memblock_t* rover;
    memblock_t* newblock;
    memblock_t* base;

    // Keep every block (header + data) a multiple of the strictest
    // alignment, so data pointers stay aligned on 64-bit hosts too.
    constexpr int align = alignof(std::max_align_t);
    size = (size + align - 1) & ~(align - 1);

    // scan through the block list,
    // looking for the first free block
    // of sufficient size,
    // throwing out any purgable blocks along the way.

    // account for size of block header
    size += sizeof(memblock_t);

    // (Kept past the level: from the end, if it holds it.)
    if (tag < PU_LEVEL)
        if (memblock_t* tail = tailFor(size))
            return takeBlock(tail, tag, user);

    // if there is a free block behind the rover,
    //  back up over them
    base = mainzone->rover;

    if (!base->prev->user)
        base = base->prev;

    rover = base;
    start = base->prev;
    // The look from the rover sees only runs that begin after it: one
    // round it, past the rover, was missed (Doom's own way: Legacy of
    // Rust's MAP13 on 32 MB left the game, 68 KiB wanted, a run of 94 free).
    // Once more then, from the run Z_Report counts.
    bool again = false;

    do {
        if (rover == start && !again) {
            again = true;
            if (memblock_t* first = runFor(size)) {
                base = rover = first;
                start = first->prev;
                continue;
            }
        }
        if (rover == start) {
            // scanned all the way around the list
            Z_Report(size);
            // (In a game: it is left, back to the launcher, saying why;
            // else the end.)
            D_OutOfMemory(size);
            I_Error("Z_Malloc: failed on allocation of %i bytes", size);
        }

        if (rover->user) {
            if (rover->tag < PU_PURGELEVEL) {
                // hit a block that can't be purged,
                //  so move base past it
                base = rover = rover->next;
            } else {
                // free the rover block (adding the size to base)

                // the rover can be the base block
                ++g_purges.blocks;
                g_purges.bytes += static_cast<unsigned>(rover->size);
                base = base->prev;
                Z_Free(dataOf(rover));
                base = base->next;
                rover = base->next;
            }
        } else
            rover = rover->next;
    } while (base->user || base->size < size);


    // found a block big enough
    extra = base->size - size;

    if (extra > MINFRAGMENT) {
        // there will be a free fragment after the allocated block
        newblock = blockAt(base, size);
        newblock->size = extra;

        // nullptr indicates free block.
        newblock->user = nullptr;
        newblock->tag = 0;
        newblock->prev = base;
        newblock->next = base->next;
        newblock->next->prev = newblock;

        base->next = newblock;
        base->size = size;
    }

    return takeBlock(base, tag, user);
}


bool Z_Contains(const void* ptr)
{
    const auto at = reinterpret_cast<std::uintptr_t>(ptr);
    const auto zone = reinterpret_cast<std::uintptr_t>(mainzone);
    return mainzone && at >= zone && at - zone < static_cast<std::uintptr_t>(mainzone->size);
}

void* Z_TryMalloc(int size, int reserve)
{
    constexpr int kHeader = static_cast<int>(sizeof(memblock_t)) + 16; // (and the rounding)
    if (!mainzone || size < 0 || g_takeable - kHeader - reserve < size)
        return nullptr;
    memblock_t* const first = runFor(size + kHeader);
    if (!first)
        return nullptr;
    mainzone->rover = first; // (Z_Malloc looks from there: it finds it)
    return Z_Malloc(size, PU_STATIC, nullptr);
}


//
// Z_FreeTags
//
void Z_FreeTags(int lowtag, int hightag)
{
    memblock_t* block;
    memblock_t* next;

    for (block = mainzone->blocklist.next; block != &mainzone->blocklist; block = next) {
        // get link before freeing
        next = block->next;

        // free block?
        if (!block->user)
            continue;

        if (block->tag >= lowtag && block->tag <= hightag)
            Z_Free(dataOf(block));
    }
}

//
// Z_CheckHeap
//
void Z_CheckHeap()
{
    memblock_t* block;
    int counted = 0;

    for (block = mainzone->blocklist.next;; block = block->next) {
        if (takeable(block))
            counted += block->size;
        if (block->next == &mainzone->blocklist) {
            if (counted != g_takeable)
                I_Error("Z_CheckHeap: %d bytes free or purgeable, Z_FreeMemory says %d\n", counted,
                        g_takeable);
            // all blocks have been hit
            break;
        }

        if (blockAt(block, block->size) != block->next)
            I_Error("Z_CheckHeap: block size does not touch the next block\n");

        if (block->next->prev != block)
            I_Error("Z_CheckHeap: next block doesn't have proper back link\n");

        if (!block->user && !block->next->user)
            I_Error("Z_CheckHeap: two consecutive free blocks\n");
    }
}


//
// Z_ChangeTag
//
int Z_Tag(const void* ptr)
{
    return blockOf(const_cast<void*>(ptr))->tag;
}

void Z_ChangeTag2(void* ptr, int tag)
{
    memblock_t* block;

    block = blockOf(ptr);

    if (block->id != ZONEID)
        I_Error("Z_ChangeTag: freed a pointer without ZONEID");

    if (tag >= PU_PURGELEVEL && reinterpret_cast<std::uintptr_t>(block->user) < 0x100)
        I_Error("Z_ChangeTag: an owner is required for purgable blocks");

    const bool was = takeable(block);
    block->tag = tag;
    if (was != takeable(block))
        g_takeable += was ? -block->size : block->size;
}

} // namespace engine
