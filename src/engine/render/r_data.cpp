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
// Revision 1.3  1997/01/29 20:10
// DESCRIPTION:
//	Preparation of data for rendering,
//	generation of lookups, caching, retrieval by name.
//
//-----------------------------------------------------------------------------


#include "game/d_cache.h"
#include "core/per_game.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "game/g_demo.h"
#include <cstddef>
#include <cstdint>
#include <cctype>
#include <cstring>
#include <cstdio>
#include <string>
#include <algorithm>
#include <unordered_map>
#include <vector>
#include <strings.h>
#include "core/z_zone.h"

#include "core/m_swap.h"

#include "wad/w_wad.h"

#include "core/doomdef.h"
#include "render/r_local.h"
#include "play/p_play.h"
#include "play/p_spec.h"
#include "core/d_items.h"

#include "core/doomstat.h"
#include "render/r_sky.h"


#include "render/r_data.h"
#include "render/r_boom.h"
#include "render/r_internal.h"
#include "sys/i_busy.h"

namespace engine {

namespace data_internal {
RenderData g_data;
} // namespace data_internal


//
// Graphics.
// DOOM graphics for walls and sprites
// is stored in vertical runs of opaque pixels (posts).
// A column is composed of zero or more posts,
// a patch or sprite is composed of zero or more columns.
//


//
// Texture definition.
// Each texture is composed of one or more patches,
// with patches being lumps stored in the WAD.
// The lumps are referenced by number, and patched
// into the rectangular texture space using origin
// and possibly other attributes.
//
struct __attribute__((packed)) mappatch_t
{
    short originx;
    short originy;
    short patch;
    short stepdir;
    short colormap;
};


//
// Texture definition.
// A DOOM wall texture is a list of patches
// which are to be combined in a predefined order.
//
// On-disk layout (TEXTURE1/TEXTURE2). Fixed-width fields: `boolean` and
// pointers no longer match the 1993 sizes. Packed because entries are only
// 2-byte aligned inside the lump and the PSP faults on unaligned word loads.
struct __attribute__((packed)) maptexture_t
{
    char name[8];
    std::int32_t masked;
    short width;
    short height;
    std::int32_t columndirectory; // OBSOLETE
    short patchcount;
    mappatch_t patches[1];
};
static_assert(offsetof(maptexture_t, patches) == 22, "maptexture_t must match the WAD layout");


// A single patch from a texture definition,
//  basically a rectangular area within
//  the texture rectangle.
struct texpatch_t
{
    // Block origin (allways UL),
    // which has allready accounted
    // for the internal origin of the patch.
    int originx;
    int originy;
    int patch;
};


// A maptexturedef_t describes a rectangular texture,
//  which is composed of one or more mappatch_t structures
//  that arrange graphic patches.
struct texture_t
{
    // Keep name for switch changing, etc.
    char name[8];
    short width;
    short height;

    // All the patches[patchcount]
    //  are drawn back to front into the cached texture.
    short patchcount;
    texpatch_t patches[1];
};


int firstflat;
static int lastflat;
static int numflats;


int lastspritelump;
static int numspritelumps;

static int numtextures;
static texture_t** textures;


static int* texturewidthmask;
// needed for texture pegging
static int* texturecompositesize;
static short** texturecolumnlump;
static unsigned int** texturecolumnofs; // (Boom: past 64 KB composites)
static byte** texturecomposite;
static std::vector<std::vector<byte>> g_compositePosts; // see R_GetMaskedColumn
static std::vector<std::vector<unsigned>> g_compositePostOfs;

// for global animation

// needed for pre rendering
fixed_t* spritewidth;
fixed_t* spriteoffset;
fixed_t* spritetopoffset;


//
// MAPTEXTURE_T CACHING
// When a texture is first needed,
//  it counts the number of composite columns
//  required in the texture and allocates space
//  for a column directory and any new columns.
// The directory will simply point inside other patches
//  if there is only one patch in a given column,
//  but any columns with multiple patches
//  will have new column_ts generated.
//


//
// R_DrawColumnInCache
// Clip and draw a column
//  from a patch into a cached post.
//
static void R_DrawColumnInCache(column_t* patch, byte* cache, int originy, int cacheheight)
{
    int count;
    int position;
    byte* source;
    byte* dest;

    dest = (byte*)cache + 3;

    while (!patch->isEnd()) {
        source = patch->pixels();
        count = patch->length;
        position = originy + patch->topdelta;

        if (position < 0) {
            count += position;
            position = 0;
        }

        if (position + count > cacheheight)
            count = cacheheight - position;

        if (count > 0)
            memcpy(cache + position, source, count);

        patch = patch->next();
    }
}


//
// R_GenerateComposite
// Using the texture definition,
//  the composite texture is created from the patches,
//  and each column is cached.
//
static void R_GenerateComposite(int texnum)
{
    byte* block;
    texture_t* texture;
    texpatch_t* patch;
    patch_t* realpatch;
    int x;
    int x1;
    int x2;
    int i;
    column_t* patchcol;
    short* collump;
    unsigned int* colofs;

    texture = textures[texnum];

    block = Z_NewArray<byte>(texturecompositesize[texnum], PU_STATIC, &texturecomposite[texnum]);

    collump = texturecolumnlump[texnum];
    colofs = texturecolumnofs[texnum];

    // Composite the columns together.
    patch = texture->patches;

    for (i = 0, patch = texture->patches; i < texture->patchcount; i++, patch++) {
        realpatch = W_CacheLumpNumAs<patch_t>(patch->patch, PU_CACHE);
        x1 = patch->originx;
        x2 = x1 + SHORT(realpatch->width);

        if (x1 < 0)
            x = 0;
        else
            x = x1;

        if (x2 > texture->width)
            x2 = texture->width;

        for (; x < x2; x++) {
            // Column does not have multiple patches?
            if (collump[x] >= 0)
                continue;

            patchcol = realpatch->column(x - x1);
            R_DrawColumnInCache(patchcol, block + colofs[x], patch->originy, texture->height);
        }
    }

    // Now that the texture has been built in column cache,
    //  it is purgable from zone memory.
    Z_ChangeTag(block, PU_CACHE);
}


//
// R_GenerateLookup
//
// A patch's width and column offsets, read without the patch itself: every
// texture's lookup needs only these, and reading whole patches here loaded
// all of a game's wall patches at start-up (10 MB for Doom II).
struct PatchHeader
{
    int width = 0;
    std::vector<int> columnofs;
};

// lump < 0: done, frees them all.
static const PatchHeader& R_PatchHeader(int lump)
{
    static std::unordered_map<int, PatchHeader> headers;
    PER_GAME(headers);
    static const PatchHeader none;
    if (lump < 0) {
        headers.clear();
        return none;
    }
    auto found = headers.find(lump);
    if (found != headers.end())
        return found->second;
    PatchHeader& header = headers[lump];
    short fields[4];
    if (W_ReadLumpPart(lump, 0, sizeof(fields), fields) != sizeof(fields))
        return header;
    const int width = std::max<int>(0, SHORT(fields[0]));
    header.columnofs.resize(static_cast<std::size_t>(width));
    const int got = W_ReadLumpPart(lump, 8, width * 4, header.columnofs.data());
    header.columnofs.resize(static_cast<std::size_t>(std::max(0, got / 4)));
    header.width = static_cast<int>(header.columnofs.size());
    return header;
}

// The startup tables kept in the game's cache (d_cache): keyed by the game's
// data and kTablesVersion.
// The kept tables' version: RAISE IT (any other value) whenever what is kept
// changes, its layout or how it is made; an older build's files are then
// deleted (DC_Sweep), not read. tools/cachetest.sh (verify) fails until it
// is raised and the new tables blessed (tests/cache/golden.txt). (Once this
// file's source digest.)
constexpr std::uint64_t kTablesVersion =
    0x9db2bd245d0f56d4ULL; // (single-patch textures: no lookups)
static std::uint64_t R_TablesKey()
{
    return DC_Mix(DC_GameKey(), kTablesVersion);
}
[[maybe_unused]] static const bool g_textureKind = DC_RegisterKind("TEX", kTablesVersion);
[[maybe_unused]] static const bool g_spriteKind = DC_RegisterKind("SPR", kTablesVersion);

static void R_GenerateLookup(int texnum);

// A texture's column lookups, made (zeroed) where it has none: a texture of
// one patch covering its whole width keeps none (R_GetColumn reads the
// patch's own column offsets: the same columns), the others' are made as
// their lookups are (Legacy of Rust: 1,021 textures of 1,831, 700 KB).
static void R_AllocLookup(int tex)
{
    if (texturecolumnlump[tex])
        return;
    const int width = textures[tex]->width;
    texturecolumnlump[tex] = Z_NewArray<short int>(width, PU_STATIC);
    texturecolumnofs[tex] = Z_NewArray<unsigned int>(width, PU_STATIC);
    std::fill_n(texturecolumnlump[tex], width, static_cast<short>(0));
    std::fill_n(texturecolumnofs[tex], width, 0u);
}

// Every texture's column lookups from the cache (false: not kept, or not
// for these textures: made the usual way).
static bool R_ReadCachedLookups()
{
    CacheReader in;
    if (!in.open(R_TablesKey(), "TEX", DC_Label("TEX", "TEXTURES")))
        return false;
    std::int32_t count = 0;
    bool ok = in.read(&count, sizeof count) && count == numtextures;
    for (int i = 0; ok && i < numtextures; i++) {
        std::int32_t sizes[3] = {}; // width, composite, lookups kept (0: one patch)
        const auto width = static_cast<std::size_t>(textures[i]->width);
        ok = in.read(sizes, sizeof sizes) && sizes[0] == textures[i]->width;
        if (ok && sizes[2]) {
            R_AllocLookup(i);
            ok = in.read(texturecolumnlump[i], width * sizeof(short)) &&
                 in.read(texturecolumnofs[i], width * sizeof(unsigned int));
        }
        texturecomposite[i] = nullptr;
        texturecompositesize[i] = sizes[1];
    }
    ok = ok && in.left() == 0;
    in.close(ok);
    return ok;
}

static void R_WriteCachedLookups()
{
    CacheWriter out;
    if (!out.open(R_TablesKey(), "TEX", DC_Label("TEX", "TEXTURES")))
        return;
    const std::int32_t count = numtextures;
    out.write(&count, sizeof count);
    for (int i = 0; i < numtextures; i++) {
        const std::int32_t sizes[3] = {textures[i]->width, texturecompositesize[i],
                                       texturecolumnlump[i] ? 1 : 0};
        const auto width = static_cast<std::size_t>(textures[i]->width);
        out.write(sizes, sizeof sizes);
        if (texturecolumnlump[i]) {
            out.write(texturecolumnlump[i], width * sizeof(short));
            out.write(texturecolumnofs[i], width * sizeof(unsigned int));
        }
    }
    out.close();
}

static void R_GenerateLookup(int texnum)
{
    texture_t* texture;
    texpatch_t* patch;
    int x;
    int x1;
    int x2;
    int i;
    short* collump;
    unsigned int* colofs;

    texture = textures[texnum];

    // Composited texture not created yet.
    texturecomposite[texnum] = nullptr;

    texturecompositesize[texnum] = 0;

    // One patch over the whole width: every column that patch's, read from
    // it as drawn (R_GetColumn); no lookups.
    if (texture->patchcount == 1) {
        const PatchHeader& only = R_PatchHeader(texture->patches[0].patch);
        if (texture->patches[0].originx <= 0 &&
            texture->patches[0].originx + only.width >= texture->width)
            return;
    }
    R_AllocLookup(texnum);
    collump = texturecolumnlump[texnum];
    colofs = texturecolumnofs[texnum];

    // Now count the number of columns
    //  that are covered by more than one patch.
    // Fill in the lump / offset, so columns
    //  with only a single patch are all done.
    std::vector<byte> patchcount(texture->width);
    patch = texture->patches;

    for (i = 0, patch = texture->patches; i < texture->patchcount; i++, patch++) {
        const PatchHeader& realpatch = R_PatchHeader(patch->patch);
        x1 = patch->originx;
        x2 = x1 + realpatch.width;

        if (x1 < 0)
            x = 0;
        else
            x = x1;

        if (x2 > texture->width)
            x2 = texture->width;
        for (; x < x2; x++) {
            patchcount[x]++;
            collump[x] = patch->patch;
            colofs[x] = LONG(realpatch.columnofs[x - x1]) + 3;
        }
    }

    for (x = 0; x < texture->width; x++) {
        if (!patchcount[x]) {
            I_Printf("R_GenerateLookup: column without a patch (%s)\n", texture->name);
            return;
        }
        // I_Error ("R_GenerateLookup: column without a patch");

        if (patchcount[x] > 1) {
            // Use the cached block.
            // (The original games' 64 KB limit on a composite is gone,
            // as in Boom: mods have larger textures.)
            collump[x] = -1;
            colofs[x] = texturecompositesize[texnum];
            texturecompositesize[texnum] += texture->height;
        }
    }
}


//
// R_GetColumn
//
byte* R_GetColumn(int tex, int col)
{
    int lump;
    int ofs;

    col &= texturewidthmask[tex];
    if (!texturecolumnlump[tex]) {
        // One patch over the whole width (R_AllocLookup): its column.
        const texpatch_t& only = textures[tex]->patches[0];
        auto* const patch = W_CacheLumpNumAs<patch_t>(only.patch, PU_CACHE);
        return reinterpret_cast<byte*>(patch) + LONG(patch->columnofs[col - only.originx]) + 3;
    }
    lump = texturecolumnlump[tex][col];
    ofs = texturecolumnofs[tex][col];

    if (lump > 0)
        return W_CacheLumpNumAs<byte>(lump, PU_CACHE) + ofs;

    if (!texturecomposite[tex])
        R_GenerateComposite(tex);

    return texturecomposite[tex] + ofs;
}


//
// Posts for a texture's columns made of several patches: runs of the
// rows its patches cover, built on first use. A see-through middle
// texture can be made of several patches (Boom maps' often are); the
// original games drew such columns from their raw pixels as if those were
// posts ("Medusa"), reading past them.
//
static void R_GenerateCompositePosts(int texnum)
{
    const texture_t* texture = textures[texnum];
    // Post rows start below 255 (the end marker).
    const int height = std::min<int>(texture->height, 254);
    std::vector<byte>& posts = g_compositePosts[texnum];
    std::vector<unsigned>& ofs = g_compositePostOfs[texnum];
    ofs.assign(static_cast<std::size_t>(texture->width), 0);
    std::vector<byte> covered(static_cast<std::size_t>(height));
    std::vector<byte> pixels(static_cast<std::size_t>(height));

    for (int x = 0; x < texture->width; ++x) {
        if (texturecolumnlump[texnum][x] >= 0)
            continue;
        // The composite's pixels first: caching patches may purge it.
        std::memcpy(pixels.data(), R_GetColumn(texnum, x), pixels.size());
        std::fill(covered.begin(), covered.end(), 0);
        for (int i = 0; i < texture->patchcount; ++i) {
            const texpatch_t& patch = texture->patches[i];
            const int x1 = patch.originx;
            const int width = R_PatchHeader(patch.patch).width;
            if (x < x1 || x >= x1 + width)
                continue;
            auto* realpatch = W_CacheLumpNumAs<patch_t>(patch.patch, PU_CACHE);
            for (const column_t* post = realpatch->column(x - x1); !post->isEnd();
                 post = post->next()) {
                const int top = std::max(0, patch.originy + post->topdelta);
                const int bottom = std::min(height, patch.originy + post->topdelta + post->length);
                for (int y = top; y < bottom; ++y)
                    covered[static_cast<std::size_t>(y)] = 1;
            }
        }
        ofs[static_cast<std::size_t>(x)] = static_cast<unsigned>(posts.size());
        for (int y = 0; y < height;) {
            if (!covered[static_cast<std::size_t>(y)]) {
                ++y;
                continue;
            }
            const int start = y;
            while (y < height && covered[static_cast<std::size_t>(y)])
                ++y;
            posts.push_back(static_cast<byte>(start));
            posts.push_back(static_cast<byte>(y - start));
            posts.push_back(0); // pad
            posts.insert(posts.end(), pixels.begin() + start, pixels.begin() + y);
            posts.push_back(0); // pad
        }
        posts.push_back(post_t::kEnd);
    }
    R_PatchHeader(-1);
}

column_t* R_GetMaskedColumn(int tex, int col)
{
    col &= texturewidthmask[tex];
    if (!texturecolumnlump[tex] || texturecolumnlump[tex][col] > 0)
        return column_t::fromPixels(R_GetColumn(tex, col));
    if (g_compositePostOfs[tex].empty())
        R_GenerateCompositePosts(tex);
    return reinterpret_cast<column_t*>(g_compositePosts[tex].data() +
                                       g_compositePostOfs[tex][static_cast<std::size_t>(col)]);
}


byte* R_TextureOwnPixels(int tex)
{
    texture_t* texture = textures[tex];
    R_AllocLookup(tex); // (one patch's: its own pixels made, as any other's)
    short* collump = texturecolumnlump[tex];
    unsigned int* colofs = texturecolumnofs[tex];
    bool owned = true;
    for (int x = 0; x < texture->width && owned; ++x)
        owned = collump[x] == -1 && colofs[x] == static_cast<unsigned>(x * texture->height);
    if (owned && texturecomposite[tex])
        return texturecomposite[tex];
    // Every column its own, in order, drawn from the patches once.
    if (texturecomposite[tex])
        Z_Free(texturecomposite[tex]);
    for (int x = 0; x < texture->width; ++x) {
        collump[x] = -1;
        colofs[x] = static_cast<unsigned>(x * texture->height);
    }
    texturecompositesize[tex] = texture->width * texture->height;
    g_compositePostOfs[static_cast<std::size_t>(tex)].clear();
    g_compositePosts[static_cast<std::size_t>(tex)].clear();
    R_GenerateComposite(tex);
    Z_ChangeTag(texturecomposite[tex], PU_STATIC); // never purged: it is the only copy
    return texturecomposite[tex];
}

column_t* R_GetColumnPosts(int tex, int col)
{
    col &= texturewidthmask[tex];
    if (texturecolumnlump[tex] && texturecolumnlump[tex][col] <= 0)
        return nullptr;
    return column_t::fromPixels(R_GetColumn(tex, col));
}

int R_TextureCount()
{
    return numtextures;
}

int R_FlatCount()
{
    return numflats;
}

int R_SpriteLumpCount()
{
    return numspritelumps;
}

int R_TextureWidth(int tex)
{
    return textures[tex]->width;
}

int R_TextureWrapWidth(int tex)
{
    return texturewidthmask[tex] + 1;
}

int R_TextureHeight(int tex)
{
    return R_Data().textureheight[tex] >> FRACBITS;
}


//
// R_InitTextures
// Initializes the texture list
//  with the textures from the world map.
//
namespace {

// A texture name as a number: its up to 8 letters, upper case, to the
// first NUL (strncasecmp's equality).
std::uint64_t textureKey(const char* name)
{
    std::uint64_t key = 0;
    for (int i = 0; i < 8 && name[i]; ++i)
        key |= static_cast<std::uint64_t>(
                   static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(name[i]))))
               << (8 * i);
    return key;
}

// The textures by name (the first of a name, as the search in order found),
// made once for the textures loaded: a map's walls look up three names a
// side, and a big map has tens of thousands of sides among thousands of
// textures.
std::unordered_map<std::uint64_t, int> g_textureIndex;
texture_t** g_textureIndexOf = nullptr;
int g_textureIndexCount = -1;

} // namespace

static void R_InitTextures()
{
    g_textureIndexCount = -1; // (the index made again for these)
    maptexture_t* mtexture;
    texture_t* texture;
    mappatch_t* mpatch;
    texpatch_t* patch;

    int i;
    int j;

    int* maptex;
    int* maptex2;
    int* maptex1;

    char name[9];
    char* names;
    char* name_p;


    int totalwidth;
    int nummappatches;
    int offset;
    int maxoff;
    int maxoff2;
    int numtextures1;
    int numtextures2;

    int* directory;

    int temp1;
    int temp2;
    int temp3;


    // Load the patch names from pnames.lmp.
    name[8] = 0;
    names = W_CacheLumpNameAs<char>("PNAMES", PU_STATIC);
    nummappatches = M_ReadInt32(names);
    name_p = names + 4;
    std::vector<int> patchlookup(nummappatches);

    for (i = 0; i < nummappatches; i++) {
        strncpy(name, name_p + i * 8, 8);
        // Not a flat or sprite of the same name (Legacy of Rust's TCMFLRE
        // is both a flat and a wall patch), unless only those have it.
        patchlookup[i] = W_CheckNumForNameIn(name, kNsGlobal);
        if (patchlookup[i] == -1)
            patchlookup[i] = W_CheckNumForName(name);
    }
    Z_Free(names);

    // Load the map texture definitions from textures.lmp.
    // The data is contained in one or two lumps,
    //  TEXTURE1 for shareware, plus TEXTURE2 for commercial.
    maptex = maptex1 = W_CacheLumpNameAs<int>("TEXTURE1", PU_STATIC);
    numtextures1 = LONG(*maptex);
    maxoff = W_LumpLength(W_GetNumForName("TEXTURE1"));
    directory = maptex + 1;

    if (W_CheckNumForName("TEXTURE2") != -1) {
        maptex2 = W_CacheLumpNameAs<int>("TEXTURE2", PU_STATIC);
        numtextures2 = LONG(*maptex2);
        maxoff2 = W_LumpLength(W_GetNumForName("TEXTURE2"));
    } else {
        maptex2 = nullptr;
        numtextures2 = 0;
        maxoff2 = 0;
    }
    numtextures = numtextures1 + numtextures2;

    textures = Z_NewArray<texture_t*>(numtextures, PU_STATIC);
    texturecolumnlump = Z_NewArray<short int*>(numtextures, PU_STATIC);
    texturecolumnofs = Z_NewArray<unsigned int*>(numtextures, PU_STATIC);
    g_compositePosts.assign(numtextures, {});
    g_compositePostOfs.assign(numtextures, {});
    texturecomposite = Z_NewArray<byte*>(numtextures, PU_STATIC);
    texturecompositesize = Z_NewArray<int>(numtextures, PU_STATIC);
    texturewidthmask = Z_NewArray<int>(numtextures, PU_STATIC);
    R_EditData().textureheight = Z_NewArray<fixed_t>(numtextures, PU_STATIC);

    totalwidth = 0;

    //	Really complex printing shit...
    temp1 = W_GetNumForName("S_START"); // P_???????
    temp2 = W_GetNumForName("S_END") - 1;
    temp3 = ((temp2 - temp1 + 63) / 64) + ((numtextures + 63) / 64);
    I_Printf("[");
    for (i = 0; i < temp3; i++)
        I_Printf(" ");
    I_Printf("         ]");
    for (i = 0; i < temp3; i++)
        I_Printf("\x8");
    I_Printf("\x8\x8\x8\x8\x8\x8\x8\x8\x8\x8");

    for (i = 0; i < numtextures; i++, directory++) {
        I_BusyTick();
        if (!(i & 63))
            I_Printf(".");

        if (i == numtextures1) {
            // Start looking in second texture file.
            maptex = maptex2;
            maxoff = maxoff2;
            directory = maptex + 1;
        }

        offset = LONG(*directory);

        if (offset > maxoff)
            I_Error("R_InitTextures: bad texture directory");

        mtexture = reinterpret_cast<maptexture_t*>(reinterpret_cast<byte*>(maptex) + offset);

        texture = textures[i] = static_cast<texture_t*>(
            Z_Malloc(sizeof(texture_t) + sizeof(texpatch_t) * (SHORT(mtexture->patchcount) - 1),
                     PU_STATIC, nullptr));

        texture->width = SHORT(mtexture->width);
        texture->height = SHORT(mtexture->height);
        texture->patchcount = SHORT(mtexture->patchcount);

        memcpy(texture->name, mtexture->name, sizeof(texture->name));
        mpatch = &mtexture->patches[0];
        patch = &texture->patches[0];

        for (j = 0; j < texture->patchcount; j++, mpatch++, patch++) {
            patch->originx = SHORT(mpatch->originx);
            patch->originy = SHORT(mpatch->originy);
            patch->patch = patchlookup[SHORT(mpatch->patch)];
            if (patch->patch == -1) {
                I_Error("R_InitTextures: Missing patch in texture %s", texture->name);
            }
        }
        texturecolumnlump[i] = nullptr; // (made as its lookups are: R_AllocLookup)
        texturecolumnofs[i] = nullptr;

        j = 1;
        while (j * 2 <= texture->width)
            j <<= 1;

        texturewidthmask[i] = j - 1;
        R_Data().textureheight[i] = texture->height << FRACBITS;

        totalwidth += texture->width;
    }

    Z_Free(maptex1);
    if (maptex2)
        Z_Free(maptex2);

    // Precalculate whatever possible: each column's patch and offset, read
    // from the patches' headers (thousands of reads on a Memory Stick), or
    // as kept in the game's cache since the last start.
    if (!R_ReadCachedLookups()) {
        for (i = 0; i < numtextures; i++)
            R_GenerateLookup(i);
        R_PatchHeader(-1);
        R_WriteCachedLookups();
    }

    // Create translation table for global animation.
    R_EditData().texturetranslation = Z_NewArray<int>((numtextures + 1), PU_STATIC);

    for (i = 0; i < numtextures; i++)
        R_Data().texturetranslation[i] = i;
}


//
// R_InitFlats
//
static void R_InitFlats()
{
    int i;

    firstflat = W_GetNumForName("F_START") + 1;
    lastflat = W_GetNumForName("F_END") - 1;
    numflats = lastflat - firstflat + 1;

    // Create translation table for global animation.
    R_EditData().flattranslation = Z_NewArray<int>((numflats + 1), PU_STATIC);

    for (i = 0; i < numflats; i++)
        R_Data().flattranslation[i] = i;
}


//
// R_InitSpriteLumps
// Finds the width and hoffset of all sprites in the wad,
//  so the sprite does not need to be cached completely
//  just for having the header info ready during rendering.
//
static void R_InitSpriteLumps()
{
    int i;

    R_EditData().firstspritelump = W_GetNumForName("S_START") + 1;
    lastspritelump = W_GetNumForName("S_END") - 1;

    numspritelumps = lastspritelump - R_Data().firstspritelump + 1;
    spritewidth = Z_NewArray<fixed_t>(numspritelumps, PU_STATIC);
    spriteoffset = Z_NewArray<fixed_t>(numspritelumps, PU_STATIC);
    spritetopoffset = Z_NewArray<fixed_t>(numspritelumps, PU_STATIC);

    // As kept in the game's cache since the last start...
    const std::size_t bytes = static_cast<std::size_t>(numspritelumps) * sizeof(fixed_t);
    CacheReader in;
    if (in.open(R_TablesKey(), "SPR", DC_Label("SPR", "SPRITES"))) {
        std::int32_t count = 0;
        const bool ok = in.read(&count, sizeof count) && count == numspritelumps &&
                        in.read(spritewidth, bytes) && in.read(spriteoffset, bytes) &&
                        in.read(spritetopoffset, bytes) && in.left() == 0;
        in.close(ok);
        if (ok)
            return;
    }
    // ...else each sprite's header (its first 8 bytes: the rest of it is
    // its picture, read when it is drawn).
    for (i = 0; i < numspritelumps; i++) {
        if (!(i & 63))
            I_Printf(".");

        short header[4] = {}; // width, height, left offset, top offset
        W_ReadLumpPart(R_Data().firstspritelump + i, 0, sizeof header, header);
        spritewidth[i] = SHORT(header[0]) << FRACBITS;
        spriteoffset[i] = SHORT(header[2]) << FRACBITS;
        spritetopoffset[i] = SHORT(header[3]) << FRACBITS;
    }
    CacheWriter out;
    if (out.open(R_TablesKey(), "SPR", DC_Label("SPR", "SPRITES"))) {
        const std::int32_t count = numspritelumps;
        out.write(&count, sizeof count);
        out.write(spritewidth, bytes);
        out.write(spriteoffset, bytes);
        out.write(spritetopoffset, bytes);
        out.close();
    }
}


//
// R_InitColormaps
//
// Boom's custom colormaps (between C_START and C_END), after COLORMAP as
// number 0; each 256-aligned, as the drawers have them.
static std::vector<lighttable_t*> g_colormaps;
static std::vector<std::string> g_colormapNames;
static const lighttable_t* g_frameColormap = nullptr;

static lighttable_t* R_LoadColormap(int lump)
{
    constexpr int kSize = (NUMCOLORMAPS + 2) * 256; // light levels, invulnerability, a spare
    auto* block = Z_NewArray<lighttable_t>(kSize + 255, PU_STATIC);
    auto* table = reinterpret_cast<lighttable_t*>((reinterpret_cast<std::uintptr_t>(block) + 255) &
                                                  ~std::uintptr_t{255});
    const int length = std::min(W_LumpLength(lump), kSize);
    W_ReadLumpPart(lump, 0, length, table);
    // A short one gets the usual table's rows past its end.
    if (!g_colormaps.empty() && length < kSize)
        std::memcpy(table + length, g_colormaps[0] + length,
                    static_cast<std::size_t>(kSize - length));
    return table;
}

static void R_InitColormaps()
{
    g_colormaps.clear();
    g_colormapNames.clear();
    g_colormaps.push_back(R_LoadColormap(W_GetNumForName("COLORMAP")));
    g_colormapNames.emplace_back("COLORMAP");
    R_EditData().colormaps = g_colormaps[0];
    g_frameColormap = g_colormaps[0];
    for (int i = 0; i < W_NumLumps(); ++i) {
        if (lumpinfo[i].nameSpace != kNsColormaps || W_LumpLength(i) < 256)
            continue;
        char name[9] = {};
        for (int k = 0; k < 8 && lumpinfo[i].name[k]; ++k)
            name[k] =
                static_cast<char>(std::toupper(static_cast<unsigned char>(lumpinfo[i].name[k])));
        // A later WAD's of the same name replaces it.
        const auto it = std::find(g_colormapNames.begin(), g_colormapNames.end(), name);
        if (it != g_colormapNames.end()) {
            g_colormaps[static_cast<std::size_t>(it - g_colormapNames.begin())] = R_LoadColormap(i);
            continue;
        }
        g_colormaps.push_back(R_LoadColormap(i));
        g_colormapNames.emplace_back(name);
    }
}

int R_ColormapNumForName(const char* name)
{
    char upper[9] = {};
    for (int i = 0; i < 8 && name[i]; ++i)
        upper[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[i])));
    const auto it = std::find(g_colormapNames.begin(), g_colormapNames.end(), upper);
    return it == g_colormapNames.end() ? -1 : static_cast<int>(it - g_colormapNames.begin());
}

const lighttable_t* R_Colormap(int number)
{
    return number > 0 && static_cast<std::size_t>(number) < g_colormaps.size()
               ? g_colormaps[static_cast<std::size_t>(number)]
               : g_colormaps[0];
}

void R_SetFrameColormap(int number)
{
    g_frameColormap = R_Colormap(number);
}

const lighttable_t* R_FrameColormap()
{
    return g_frameColormap;
}

const lighttable_t* R_SectorColormap(const sector_t* sector)
{
    return sector->tint >= 0 ? R_Colormap(sector->tint) : g_frameColormap;
}


//
// R_InitData
// Locates all the lumps
//  that will be used by all views
// Must be called after W_Init.
//
void R_InitData()
{
    // Each step's time and Memory Stick reads, logged after (where a game's
    // start goes).
    struct Step
    {
        const char* name;
        std::uint64_t micros;
        std::uint32_t reads;
        std::uint64_t bytes;
    };
    std::vector<Step> steps;
    auto& clock = platform::system();
    auto run = [&](const char* name, void (*init)()) {
        const WadReadStats before = W_ReadStats();
        const std::uint64_t start = clock.microseconds();
        init();
        const WadReadStats after = W_ReadStats();
        steps.push_back({name, clock.microseconds() - start, after.reads - before.reads,
                         after.bytes - before.bytes});
    };
    R_ForgetTranMap();
    run("textures", R_InitTextures);
    I_Printf("\nInitTextures");
    run("flats", R_InitFlats);
    I_Printf("\nInitFlats");
    run("sprites", R_InitSpriteLumps);
    I_Printf("\nInitSprites");
    run("colormaps", R_InitColormaps);
    I_Printf("\nInitColormaps");
    std::string line;
    for (const Step& step : steps) {
        char part[96];
        std::snprintf(part, sizeof part, "%s%s %u ms (%u reads, %u KiB)", line.empty() ? "" : ", ",
                      step.name, static_cast<unsigned>(step.micros / 1000),
                      static_cast<unsigned>(step.reads), static_cast<unsigned>(step.bytes / 1024));
        line += part;
    }
    I_Printf("\nR_InitData: %s\n", line.c_str());
}


//
// R_FlatNumForName
// Retrieval, get a flat number for a flat name.
//
int R_FlatNumForName(const char* name)
{
    const int i = R_CheckFlatNumForName(name);
    if (i == -1) {
        char namet[9] = {};
        memcpy(namet, name, 8);
        I_Error("R_FlatNumForName: %s not found", namet);
    }
    return i;
}

int R_CheckFlatNumForName(const char* name)
{
    // Between flat markers first: a wall patch or sprite may have the name
    // too (later WADs' lumps would hide the flat).
    int i = W_CheckNumForNameIn(name, kNsFlats);
    if (i == -1)
        i = W_CheckNumForName(name);
    if (i < firstflat || i > lastflat)
        return -1;
    return i - firstflat;
}


//
// R_CheckTextureNumForName
// Check whether texture is available.
// Filter out NoTexture indicator.
//
int R_CheckTextureNumForName(const char* name)
{
    // "NoTexture" marker.
    if (name[0] == '-')
        return 0;

    if (g_textureIndexOf != textures || g_textureIndexCount != numtextures) {
        g_textureIndex.clear();
        g_textureIndex.reserve(static_cast<std::size_t>(numtextures) * 2);
        for (int i = 0; i < numtextures; i++)
            g_textureIndex.emplace(textureKey(textures[i]->name), i);
        g_textureIndexOf = textures;
        g_textureIndexCount = numtextures;
    }
    const auto found = g_textureIndex.find(textureKey(name));
    return found == g_textureIndex.end() ? -1 : found->second;
}


//
// R_TextureNumForName
// Calls R_CheckTextureNumForName,
//  aborts with error message.
//
int R_TextureNumForName(const char* name)
{
    int i;

    i = R_CheckTextureNumForName(name);

    if (i == -1) {
        I_Error("R_TextureNumForName: %s not found", name);
    }
    return i;
}


//
// R_PrecacheLevel
// Preloads all relevant graphics for the level.
//
static int flatmemory;
static int texturememory;
static int spritememory;

void R_PrecacheLevel()
{
    int i;
    int j;
    int k;
    int lump;

    texture_t* texture;
    spriteframe_t* sf;

    if (G_DemoPlayback())
        return;

    // Precache flats.
    std::vector<char> flatpresent(numflats);

    for (i = 0; i < P_Level().sectors.size(); i++) {
        flatpresent[P_Level().sectors[i].floorpic] = 1;
        flatpresent[P_Level().sectors[i].ceilingpic] = 1;
    }

    P_MarkAnimatedFlats(flatpresent);

    flatmemory = 0;

    for (i = 0; i < numflats; i++) {
        I_BusyTick();
        if (flatpresent[i]) {
            lump = firstflat + i;
            flatmemory += lumpinfo[lump].size;
            W_CacheLumpNum(lump, PU_CACHE);
        }
    }

    // Precache textures.
    std::vector<char> texturepresent(numtextures);

    for (i = 0; i < P_Level().sides.size(); i++) {
        texturepresent[P_Level().sides[i].toptexture] = 1;
        texturepresent[P_Level().sides[i].midtexture] = 1;
        texturepresent[P_Level().sides[i].bottomtexture] = 1;
    }

    // Sky texture is always present.
    // Note that F_SKY1 is the name used to
    //  indicate a sky floor/ceiling as a flat,
    //  while the sky texture is stored like
    //  a wall texture, with an episode dependend
    //  name.
    texturepresent[R_Data().skytexture] = 1;
    P_MarkAnimatedTextures(texturepresent);

    texturememory = 0;
    for (i = 0; i < numtextures; i++) {
        I_BusyTick();
        if (!texturepresent[i])
            continue;

        texture = textures[i];

        for (j = 0; j < texture->patchcount; j++) {
            lump = texture->patches[j].patch;
            texturememory += lumpinfo[lump].size;
            W_CacheLumpNum(lump, PU_CACHE);
        }
    }

    // Precache sprites: with room to spare, all of them (projectiles,
    // puffs and the like appear only later); otherwise what the level's
    // things, the weapons and the common effects can show.
    std::vector<char> spritepresent(numsprites);
    constexpr int kRoomForAllSprites = 24 * 1024 * 1024;
    if (Z_ZoneSize() >= kRoomForAllSprites) {
        std::fill(spritepresent.begin(), spritepresent.end(), 1);
    } else {
        std::vector<char> seen(static_cast<std::size_t>(numstates));
        auto markStates = [&](int state) {
            for (; state > S_NULL && state < numstates && !seen[state];
                 state = states[state].nextstate) {
                seen[state] = 1;
                spritepresent[states[state].sprite] = 1;
            }
        };
        auto markType = [&](int type) {
            const mobjinfo_t& info = mobjinfo[type];
            for (int state :
                 {info.spawnstate, info.seestate, info.painstate, info.meleestate,
                  info.missilestate, info.deathstate, info.xdeathstate, info.raisestate})
                markStates(state);
        };
        for (const mobj_t* mo : P_Mobjs())
            markType(mo->type);
        for (int type : {MT_PUFF, MT_BLOOD, MT_TFOG, MT_IFOG})
            markType(type);
        for (const weaponinfo_t* w = weaponinfo; w != weaponinfo + NUMWEAPONS; ++w)
            for (int state : {w->upstate, w->downstate, w->readystate, w->atkstate, w->flashstate})
                markStates(state);
    }

    spritememory = 0;
    for (i = 0; i < numsprites; i++) {
        I_BusyTick();
        if (!spritepresent[i])
            continue;

        for (j = 0; j < R_Data().sprites[i].numframes; j++) {
            sf = &R_Data().sprites[i].spriteframes[j];
            if (sf->rotate < 0)
                continue; // (a frame the WADs have no picture for)
            for (k = 0; k < 8; k++) {
                lump = R_Data().firstspritelump + sf->lump[k];
                spritememory += lumpinfo[lump].size;
                W_CacheLumpNum(lump, PU_CACHE);
            }
        }
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(spritewidth, g_textureIndex, g_textureIndexOf, g_textureIndexCount, spriteoffset,
         data_internal::g_data, lastspritelump, spritetopoffset, firstflat, flatmemory, g_colormaps,
         numtextures, spritememory, texturememory, numspritelumps, g_colormapNames, g_frameColormap,
         g_compositePosts, texturecolumnofs, texturecomposite, texturewidthmask, texturecolumnlump,
         g_compositePostOfs, texturecompositesize, lastflat, numflats, textures);

} // namespace engine
