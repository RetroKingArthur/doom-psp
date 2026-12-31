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
//	Gamma correction LUT stuff.
//	Functions to draw patches (by post) directly to screen.
//	Functions to blit a block to the screen.
//
//-----------------------------------------------------------------------------


#include "sys/i_system.h"
#include "core/per_game.h"
#include "render/r_local.h"

#include "core/doomdef.h"
#include "core/doomdata.h"

#include "core/m_bbox.h"
#include "core/m_swap.h"

#include "render/v_video.h"

#include <cstdint>

#include <vector>

#include <algorithm>

namespace engine {


// File-private functions used before their definition.


// Screens 0-3 are each g_screenBytes, SCREENPITCH to a row, SCREENWIDTH of
// it used. One block holds the four, as big as WIDE's frame until NATIVE's
// is shown (V_FitScreens): the memory it takes then is not taken before.
static byte* screenBuffers[5];
static byte* g_screenBlock = nullptr;
static std::size_t g_screenBytes = 0;
byte* const (&screens)[5] = screenBuffers;

void V_SetScreen(int index, byte* pixels)
{
    screenBuffers[index] = pixels;
}

static int dirtybox[4];


// Now where did these came from?
const byte gammatable[5][256] = {
    {1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  11,  12,  13,  14,  15,  16,  17,  18,  19,
     20,  21,  22,  23,  24,  25,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,
     39,  40,  41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  52,  53,  54,  55,  56,  57,
     58,  59,  60,  61,  62,  63,  64,  65,  66,  67,  68,  69,  70,  71,  72,  73,  74,  75,  76,
     77,  78,  79,  80,  81,  82,  83,  84,  85,  86,  87,  88,  89,  90,  91,  92,  93,  94,  95,
     96,  97,  98,  99,  100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
     115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 128, 129, 130, 131, 132,
     133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151,
     152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170,
     171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189,
     190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208,
     209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227,
     228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246,
     247, 248, 249, 250, 251, 252, 253, 254, 255},

    {2,   4,   5,   7,   8,   10,  11,  12,  14,  15,  16,  18,  19,  20,  21,  23,  24,  25,  26,
     27,  29,  30,  31,  32,  33,  34,  36,  37,  38,  39,  40,  41,  42,  44,  45,  46,  47,  48,
     49,  50,  51,  52,  54,  55,  56,  57,  58,  59,  60,  61,  62,  63,  64,  65,  66,  67,  69,
     70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  81,  82,  83,  84,  85,  86,  87,  88,
     89,  90,  91,  92,  93,  94,  95,  96,  97,  98,  99,  100, 101, 102, 103, 104, 105, 106, 107,
     108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126,
     127, 128, 129, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144,
     145, 146, 147, 148, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162,
     163, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 175, 176, 177, 178, 179,
     180, 181, 182, 183, 184, 185, 186, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 196,
     197, 198, 199, 200, 201, 202, 203, 204, 205, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214,
     214, 215, 216, 217, 218, 219, 220, 221, 222, 222, 223, 224, 225, 226, 227, 228, 229, 230, 230,
     231, 232, 233, 234, 235, 236, 237, 237, 238, 239, 240, 241, 242, 243, 244, 245, 245, 246, 247,
     248, 249, 250, 251, 252, 252, 253, 254, 255},

    {4,   7,   9,   11,  13,  15,  17,  19,  21,  22,  24,  26,  27,  29,  30,  32,  33,  35,  36,
     38,  39,  40,  42,  43,  45,  46,  47,  48,  50,  51,  52,  54,  55,  56,  57,  59,  60,  61,
     62,  63,  65,  66,  67,  68,  69,  70,  72,  73,  74,  75,  76,  77,  78,  79,  80,  82,  83,
     84,  85,  86,  87,  88,  89,  90,  91,  92,  93,  94,  95,  96,  97,  98,  100, 101, 102, 103,
     104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 114, 115, 116, 117, 118, 119, 120, 121,
     122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 133, 134, 135, 136, 137, 138, 139,
     140, 141, 142, 143, 144, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 153, 154, 155, 156,
     157, 158, 159, 160, 160, 161, 162, 163, 164, 165, 166, 166, 167, 168, 169, 170, 171, 172, 172,
     173, 174, 175, 176, 177, 178, 178, 179, 180, 181, 182, 183, 183, 184, 185, 186, 187, 188, 188,
     189, 190, 191, 192, 193, 193, 194, 195, 196, 197, 197, 198, 199, 200, 201, 201, 202, 203, 204,
     205, 206, 206, 207, 208, 209, 210, 210, 211, 212, 213, 213, 214, 215, 216, 217, 217, 218, 219,
     220, 221, 221, 222, 223, 224, 224, 225, 226, 227, 228, 228, 229, 230, 231, 231, 232, 233, 234,
     235, 235, 236, 237, 238, 238, 239, 240, 241, 241, 242, 243, 244, 244, 245, 246, 247, 247, 248,
     249, 250, 251, 251, 252, 253, 254, 254, 255},

    {8,   12,  16,  19,  22,  24,  27,  29,  31,  34,  36,  38,  40,  41,  43,  45,  47,  49,  50,
     52,  53,  55,  57,  58,  60,  61,  63,  64,  65,  67,  68,  70,  71,  72,  74,  75,  76,  77,
     79,  80,  81,  82,  84,  85,  86,  87,  88,  90,  91,  92,  93,  94,  95,  96,  98,  99,  100,
     101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119,
     120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 135, 136, 137,
     138, 139, 140, 141, 142, 143, 143, 144, 145, 146, 147, 148, 149, 150, 150, 151, 152, 153, 154,
     155, 155, 156, 157, 158, 159, 160, 160, 161, 162, 163, 164, 165, 165, 166, 167, 168, 169, 169,
     170, 171, 172, 173, 173, 174, 175, 176, 176, 177, 178, 179, 180, 180, 181, 182, 183, 183, 184,
     185, 186, 186, 187, 188, 189, 189, 190, 191, 192, 192, 193, 194, 195, 195, 196, 197, 197, 198,
     199, 200, 200, 201, 202, 202, 203, 204, 205, 205, 206, 207, 207, 208, 209, 210, 210, 211, 212,
     212, 213, 214, 214, 215, 216, 216, 217, 218, 219, 219, 220, 221, 221, 222, 223, 223, 224, 225,
     225, 226, 227, 227, 228, 229, 229, 230, 231, 231, 232, 233, 233, 234, 235, 235, 236, 237, 237,
     238, 238, 239, 240, 240, 241, 242, 242, 243, 244, 244, 245, 246, 246, 247, 247, 248, 249, 249,
     250, 251, 251, 252, 253, 253, 254, 254, 255},

    {16,  23,  28,  32,  36,  39,  42,  45,  48,  50,  53,  55,  57,  60,  62,  64,  66,  68,  69,
     71,  73,  75,  76,  78,  80,  81,  83,  84,  86,  87,  89,  90,  92,  93,  94,  96,  97,  98,
     100, 101, 102, 103, 105, 106, 107, 108, 109, 110, 112, 113, 114, 115, 116, 117, 118, 119, 120,
     121, 122, 123, 124, 125, 126, 128, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139,
     140, 141, 142, 143, 143, 144, 145, 146, 147, 148, 149, 150, 150, 151, 152, 153, 154, 155, 155,
     156, 157, 158, 159, 159, 160, 161, 162, 163, 163, 164, 165, 166, 166, 167, 168, 169, 169, 170,
     171, 172, 172, 173, 174, 175, 175, 176, 177, 177, 178, 179, 180, 180, 181, 182, 182, 183, 184,
     184, 185, 186, 187, 187, 188, 189, 189, 190, 191, 191, 192, 193, 193, 194, 195, 195, 196, 196,
     197, 198, 198, 199, 200, 200, 201, 202, 202, 203, 203, 204, 205, 205, 206, 207, 207, 208, 208,
     209, 210, 210, 211, 211, 212, 213, 213, 214, 214, 215, 216, 216, 217, 217, 218, 219, 219, 220,
     220, 221, 221, 222, 223, 223, 224, 224, 225, 225, 226, 227, 227, 228, 228, 229, 229, 230, 230,
     231, 232, 232, 233, 233, 234, 234, 235, 235, 236, 236, 237, 237, 238, 239, 239, 240, 240, 241,
     241, 242, 242, 243, 243, 244, 244, 245, 245, 246, 246, 247, 247, 248, 248, 249, 249, 250, 250,
     251, 251, 252, 252, 253, 254, 254, 255, 255}};


//
// V_MarkRect
//
void V_MarkRect(int x, int y, int width, int height)
{
    M_AddToBox(dirtybox, x, y);
    M_AddToBox(dirtybox, x + width - 1, y + height - 1);
}


// Where the classic screen's row 0 is on a screen: the frame's
// TALLSCREENDELTA; the status bar's background (4) is its own rows.
static int classicTop(int scrn)
{
    return scrn == 4 ? 0 : TALLSCREENDELTA;
}

//
// V_CopyRect
//
void V_CopyRect(int srcx, int srcy, int srcscrn, int width, int height, int destx, int desty,
                int destscrn)
{
    byte* src;
    byte* dest;

    srcx += WIDESCREENDELTA;
    destx += WIDESCREENDELTA;
    srcy += classicTop(srcscrn);
    desty += classicTop(destscrn);

#ifdef RANGECHECK
    if (srcx < 0 || srcx + width > SCREENWIDTH || srcy < 0 || srcy + height > SCREENHEIGHT ||
        destx < 0 || destx + width > SCREENWIDTH || desty < 0 || desty + height > SCREENHEIGHT ||
        (unsigned)srcscrn > 4 || (unsigned)destscrn > 4) {
        I_Error("Bad V_CopyRect");
    }
#endif
    V_MarkRect(destx, desty, width, height);

    src = screens[srcscrn] + SCREENPITCH * srcy + srcx;
    dest = screens[destscrn] + SCREENPITCH * desty + destx;

    for (; height > 0; height--) {
        memcpy(dest, src, width);
        src += SCREENPITCH;
        dest += SCREENPITCH;
    }
}

// The 2024 re-release's full-screen pictures and status bar are widescreen
// (560 and 576 columns, the classic 320 in the middle). Wider than the
// classic screen, a patch is drawn centred on where it would go and cropped
// to the frame: as much of it as the frame shows. Narrower ones are drawn
// as they are. x is in the frame (WIDESCREENDELTA added). Returns the
// columns to draw, [first, last), and moves x to the first.
static void cropWide(const patch_t* patch, int& x, int& first, int& last)
{
    const int width = SHORT(patch->width);
    first = 0;
    last = width;
    if (width <= ORIGWIDTH)
        return;
    x -= (width - ORIGWIDTH) / 2;
    if (x < 0) {
        first = -x;
        x = 0;
    }
    last = std::min(width, first + SCREENWIDTH - x);
}

namespace {

struct IdentityTable
{
    byte map[256];
    IdentityTable()
    {
        for (int i = 0; i < 256; ++i)
            map[i] = static_cast<byte>(i);
    }
};

const IdentityTable g_identity;
const byte* g_patchRemap = g_identity.map;

} // namespace

// ---------------------------------------------------------------------------
// Pages drawn tall (V_TallPage): at NATIVE, the classic screen's 200 rows as
// 240, Doom's pixel shape (a 320x200 picture was shown 4:3) on the PSP's
// square pixels; centred, black above and below. Its row r is the frame's
// rows tallRow(r) up to tallRow(r + 1): every fifth row twice.
// ---------------------------------------------------------------------------
namespace {

int g_tallPages = 0; // V_TallPage scopes open

constexpr int kTallHeight = ORIGHEIGHT * 6 / 5;

bool tallNow(int scrn)
{
    return g_tallPages > 0 && SQUAREPIXELS && scrn != 4 && SCREENHEIGHT >= kTallHeight;
}

int tallRow(int r)
{
    const int scaled = r * 6;
    const int floorDiv = scaled >= 0 ? scaled / 5 : -((-scaled + 4) / 5);
    return (SCREENHEIGHT - kTallHeight) / 2 + floorDiv;
}

// A patch column drawn tall: its pixels from the classic row `top` down, at
// the frame's column x of screen scrn.
void drawTallColumn(const column_t* column, int x, int top, int scrn, const byte* remap)
{
    byte* const screen = screens[scrn];
    for (; !column->isEnd(); column = column->next()) {
        const byte* source = column->pixels();
        for (int k = 0; k < column->length; ++k) {
            const byte colour = remap[source[k]];
            const int row = top + column->topdelta + k;
            const int end = std::min(tallRow(row + 1), SCREENHEIGHT);
            for (int y = std::max(tallRow(row), 0); y < end; ++y)
                screen[y * SCREENPITCH + x] = colour;
        }
    }
}

} // namespace

V_TallPage::V_TallPage()
{
    ++g_tallPages;
}

V_TallPage::~V_TallPage()
{
    --g_tallPages;
}

int V_ClassicY(int y)
{
    return tallNow(0) ? tallRow(y) : y + TALLSCREENDELTA;
}

// A full-screen picture (the title, help, intermission backgrounds...) made
// for the classic screen leaves the widescreen frame's sides (and NATIVE's
// rows above and below): black there, not what was drawn before. (x, y: its
// top-left in the frame.)
static void blankBesidePicture(const patch_t* patch, int x, int y, int last, int first, int scrn)
{
    if ((WIDESCREENDELTA == 0 && TALLSCREENDELTA == 0) || y != classicTop(scrn) ||
        SHORT(patch->height) != ORIGHEIGHT || SHORT(patch->width) < ORIGWIDTH)
        return;
    const byte black = g_patchRemap[0];
    const int right = x + (last - first);
    // (Drawn tall: its rows are more.)
    const int top = tallNow(scrn) ? tallRow(0) : y;
    const int bottom = tallNow(scrn) ? tallRow(ORIGHEIGHT) : y + ORIGHEIGHT;
    for (int row = 0; row < SCREENHEIGHT; ++row) {
        byte* line = screens[scrn] + row * SCREENPITCH;
        if (row < top || row >= bottom) {
            std::memset(line, black, SCREENWIDTH);
            continue;
        }
        if (x > 0)
            std::memset(line, black, std::min(x, SCREENWIDTH));
        if (right < SCREENWIDTH)
            std::memset(line + std::max(right, 0), black, SCREENWIDTH - std::max(right, 0));
    }
}


//
// V_DrawPatch
// Masks a column based masked pic to the screen.
//

void V_SetPatchRemap(const byte* remap)
{
    g_patchRemap = remap ? remap : g_identity.map;
}

const byte* V_PatchRemap()
{
    return g_patchRemap;
}

void V_DrawPageFilled(const patch_t* patch)
{
    if (!patch)
        return;
    const int w = SHORT(patch->width), h = SHORT(patch->height);
    if (w <= 0 || h <= 0)
        return;
    // Its pixels, once (black where it has none), kept for the next frames.
    static const patch_t* decodedOf = nullptr;
    static std::vector<byte> pixels;
    PER_GAME(decodedOf, pixels);
    if (decodedOf != patch) {
        pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
        for (int col = 0; col < w; ++col)
            for (const post_t* post = patch->column(col); !post->isEnd(); post = post->next())
                for (int i = 0; i < post->length && post->topdelta + i < h; ++i)
                    pixels[static_cast<std::size_t>((post->topdelta + i) * w + col)] =
                        post->pixels()[i];
        decodedOf = patch;
    }
    // Covering the frame: the larger of the two scales, the middle kept.
    // (In 16.16: frame pixel to picture pixel.)
    const std::int64_t byWidth = (static_cast<std::int64_t>(w) << 16) / SCREENWIDTH;
    const std::int64_t byHeight = (static_cast<std::int64_t>(h) << 16) / SCREENHEIGHT;
    const std::int64_t step = std::min(byWidth, byHeight);
    const std::int64_t startX = ((static_cast<std::int64_t>(w) << 16) - step * SCREENWIDTH) / 2;
    const std::int64_t startY = ((static_cast<std::int64_t>(h) << 16) - step * SCREENHEIGHT) / 2;
    const byte* const remap = g_patchRemap;
    std::vector<int> columns(static_cast<std::size_t>(SCREENWIDTH));
    for (int x = 0; x < SCREENWIDTH; ++x)
        columns[static_cast<std::size_t>(x)] =
            std::clamp(static_cast<int>((startX + step * x) >> 16), 0, w - 1);
    for (int y = 0; y < SCREENHEIGHT; ++y) {
        const int row = std::clamp(static_cast<int>((startY + step * y) >> 16), 0, h - 1);
        const byte* const from = pixels.data() + static_cast<std::size_t>(row) * w;
        byte* const to = screens[0] + static_cast<std::size_t>(y) * SCREENPITCH;
        for (int x = 0; x < SCREENWIDTH; ++x) {
            const byte c = from[columns[static_cast<std::size_t>(x)]];
            to[x] = remap ? remap[c] : c;
        }
    }
    V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT);
}

void V_DrawPatch(int x, int y, int scrn, patch_t* patch)
{
    int count;
    int col;
    column_t* column;
    byte* desttop;
    byte* dest;
    byte* source;
    int w;

    y -= SHORT(patch->topoffset);
    x -= SHORT(patch->leftoffset);
    x += WIDESCREENDELTA;
    const int classicY = y;
    y += classicTop(scrn);
    int first;
    int last;
    cropWide(patch, x, first, last);
    blankBesidePicture(patch, x, y, last, first, scrn);
    if (tallNow(scrn) && x >= 0 && x + (last - first) <= SCREENWIDTH) {
        for (int col = first; col < last; ++col)
            drawTallColumn(patch->column(col), x + col - first, classicY, scrn, g_patchRemap);
        if (!scrn)
            V_MarkRect(x, std::max(0, tallRow(classicY)), last - first,
                       std::min(tallRow(classicY + SHORT(patch->height)), SCREENHEIGHT) -
                           std::max(0, tallRow(classicY)));
        return;
    }
#ifdef RANGECHECK
    if (x < 0 || x + (last - first) > SCREENWIDTH || y < 0 ||
        y + SHORT(patch->height) > SCREENHEIGHT || (unsigned)scrn > 4) {
        // No I_Error abort - what is up with TNT.WAD? (Logged a few times
        // only: drawn every frame, it would fill the log, and the PSP's
        // Memory Stick with it.)
        static int logged = 0;
        PER_GAME(logged);
        if (logged < 8) {
            I_Printf("Patch at %d,%d exceeds LFB\n", x, y);
            I_Printf("V_DrawPatch: bad patch (ignored)%s\n",
                     ++logged == 8 ? "; no more of these logged" : "");
        }
        return;
    }
#endif

    if (!scrn)
        V_MarkRect(x, y, last - first, SHORT(patch->height));

    col = first;
    desttop = screens[scrn] + y * SCREENPITCH + x;

    w = SHORT(patch->width);

    for (; col < last; x++, col++, desttop++) {
        column = patch->column(col);

        // step through the posts in a column
        while (!column->isEnd()) {
            source = column->pixels();
            dest = desttop + column->topdelta * SCREENPITCH;
            count = column->length;

            while (count--) {
                *dest = g_patchRemap[*source++];
                dest += SCREENPITCH;
            }
            column = column->next();
        }
    }
}

//
// V_DrawPatchFlipped
// Masks a column based masked pic to the screen.
// Flips horizontally, e.g. to mirror face.
//
void V_DrawPatchFlipped(int x, int y, int scrn, patch_t* patch)
{
    int count;
    int col;
    column_t* column;
    byte* desttop;
    byte* dest;
    byte* source;
    int w;

    y -= SHORT(patch->topoffset);
    x -= SHORT(patch->leftoffset);
    x += WIDESCREENDELTA;
    const int classicY = y;
    y += classicTop(scrn);
    int first;
    int last;
    cropWide(patch, x, first, last);
    blankBesidePicture(patch, x, y, last, first, scrn);
    if (tallNow(scrn) && x >= 0 && x + (last - first) <= SCREENWIDTH) {
        const int width = SHORT(patch->width);
        for (int col = first; col < last; ++col)
            drawTallColumn(patch->column(width - 1 - col), x + col - first, classicY, scrn,
                           g_patchRemap);
        if (!scrn)
            V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT);
        return;
    }
#ifdef RANGECHECK
    if (x < 0 || x + (last - first) > SCREENWIDTH || y < 0 ||
        y + SHORT(patch->height) > SCREENHEIGHT || (unsigned)scrn > 4) {
        I_Printf("Patch origin %d,%d exceeds LFB\n", x, y);
        I_Error("Bad V_DrawPatch in V_DrawPatchFlipped");
    }
#endif

    if (!scrn)
        V_MarkRect(x, y, last - first, SHORT(patch->height));

    col = first;
    desttop = screens[scrn] + y * SCREENPITCH + x;

    w = SHORT(patch->width);

    for (; col < last; x++, col++, desttop++) {
        column = patch->column(w - 1 - col);

        // step through the posts in a column
        while (!column->isEnd()) {
            source = column->pixels();
            dest = desttop + column->topdelta * SCREENPITCH;
            count = column->length;

            while (count--) {
                *dest = g_patchRemap[*source++];
                dest += SCREENPITCH;
            }
            column = column->next();
        }
    }
}


void V_DrawPatchColumn(int x, patch_t* patch, int col)
{
    if (tallNow(0)) {
        drawTallColumn(patch->column(col), x, 0, 0, g_identity.map);
        return;
    }
    byte* const desttop = screens[0] + V_ClassicY(0) * SCREENPITCH + x;
    for (const column_t* column = patch->column(col); !column->isEnd(); column = column->next()) {
        const byte* source = column->pixels();
        byte* dest = desttop + column->topdelta * SCREENPITCH;
        for (int count = column->length; count > 0; --count) {
            *dest = *source++;
            dest += SCREENPITCH;
        }
    }
}

void V_DrawPatchScaled(int x, int y, int scrn, patch_t* patch, int scale)
{
    x += WIDESCREENDELTA - SHORT(patch->leftoffset) * scale;
    if (tallNow(scrn)) {
        // (Drawn tall: each of its rows the frame's rows of `scale` classic ones.)
        const int top = y - SHORT(patch->topoffset) * scale;
        const int width = SHORT(patch->width);
        byte* const screen = screens[scrn];
        for (int col = 0; col < width; ++col)
            for (const column_t* column = patch->column(col); !column->isEnd();
                 column = column->next()) {
                const byte* source = column->pixels();
                for (int k = 0; k < column->length; ++k) {
                    const byte colour = g_patchRemap[source[k]];
                    const int row = top + (column->topdelta + k) * scale;
                    const int end = std::min(tallRow(row + scale), SCREENHEIGHT);
                    for (int py = std::max(tallRow(row), 0); py < end; ++py)
                        for (int dx = 0; dx < scale; ++dx) {
                            const int px = x + col * scale + dx;
                            if (px >= 0 && px < SCREENWIDTH)
                                screen[py * SCREENPITCH + px] = colour;
                        }
                }
            }
        if (scrn == 0)
            V_MarkRect(0, 0, SCREENWIDTH, SCREENHEIGHT);
        return;
    }
    y += classicTop(scrn) - SHORT(patch->topoffset) * scale;
    const int width = SHORT(patch->width);
    byte* const screen = screens[scrn];
    for (int col = 0; col < width; ++col) {
        for (const column_t* column = patch->column(col); !column->isEnd();
             column = column->next()) {
            const byte* source = column->pixels();
            for (int k = 0; k < column->length; ++k) {
                const byte colour = g_patchRemap[source[k]];
                const int top = y + (column->topdelta + k) * scale;
                const int left = x + col * scale;
                for (int dy = 0; dy < scale; ++dy) {
                    const int py = top + dy;
                    if (py < 0 || py >= SCREENHEIGHT)
                        continue;
                    for (int dx = 0; dx < scale; ++dx) {
                        const int px = left + dx;
                        if (px >= 0 && px < SCREENWIDTH)
                            screen[py * SCREENPITCH + px] = colour;
                    }
                }
            }
        }
    }
    if (scrn == 0)
        V_MarkRect(std::max(0, x), std::max(0, y), width * scale, SHORT(patch->height) * scale);
}


void V_DrawPatchPercent(int left, int top, patch_t* patch, int percent)
{
    // The first of the frame's pixels that shows the screen's pixel v or one
    // after it; a frame's pixel shows the screen's p * 100 / percent.
    const auto first = [percent](int v) { return std::max(0, (v * percent + 99) / 100); };
    const int right = std::min(first(left + SHORT(patch->width)), SCREENWIDTH);
    const int bottom = std::min(first(top + SHORT(patch->height)), SCREENHEIGHT);
    for (int x = first(left); x < right; ++x) {
        for (const column_t* column = patch->column(x * 100 / percent - left); !column->isEnd();
             column = column->next()) {
            const byte* const source = column->pixels();
            const int post = top + column->topdelta;
            const int end = std::min(first(post + column->length), SCREENHEIGHT);
            for (int y = first(post); y < end; ++y)
                screens[0][y * SCREENPITCH + x] = g_patchRemap[source[y * 100 / percent - post]];
        }
    }
    if (first(left) < right && first(top) < bottom)
        V_MarkRect(first(left), first(top), right - first(left), bottom - first(top));
}


//
// V_DrawPatchDirect
// Draws directly to the screen on the pc.
//
void V_DrawPatchDirect(int x, int y, int scrn, patch_t* patch)
{
    V_DrawPatch(x, y, scrn, patch);

    /*
    int		count;
    int		col; 
    column_t*	column; 
    byte*	desttop;
    byte*	dest;
    byte*	source; 
    int		w; 
	 
    y -= SHORT(patch->topoffset); 
    x -= SHORT(patch->leftoffset); 

#ifdef RANGECHECK 
    if (x<0
	||x+SHORT(patch->width) >SCREENWIDTH
	|| y<0
	|| y+SHORT(patch->height)>SCREENHEIGHT 
	|| (unsigned)scrn>4)
    {
	I_Error ("Bad V_DrawPatchDirect");
    }
#endif 
 
    //	V_MarkRect (x, y, SHORT(patch->width), SHORT(patch->height)); 
    desttop = destscreen + y*SCREENWIDTH/4 + (x>>2); 
	 
    w = SHORT(patch->width); 
    for ( col = 0 ; col<w ; col++) 
    { 
	outp (SC_INDEX+1,1<<(x&3)); 
	column = (column_t *)((byte *)patch + LONG(patch->columnofs[col])); 
 
	// step through the posts in a column 
	 
	while (!column->isEnd() ) 
	{ 
	    source = (byte *)column + 3; 
	    dest = desttop + column->topdelta*SCREENWIDTH/4; 
	    count = column->length; 
 
	    while (count--) 
	    { 
		*dest = *source++; 
		dest += SCREENWIDTH/4; 
	    } 
	    column = (column_t *)(  (byte *)column + column->length 
				    + 4 ); 
	} 
	if ( ((++x)&3) == 0 ) 
	    desttop++;	// go to next byte, not next plane 
    }*/
}


//
// V_DrawBlock
// Draw a linear block of pixels into the view buffer.
//
void V_DrawBlock(int x, int y, int scrn, int width, int height, byte* src)
{
    byte* dest;

#ifdef RANGECHECK
    if (x < 0 || x + width > SCREENWIDTH || y < 0 || y + height > SCREENHEIGHT ||
        (unsigned)scrn > 4) {
        I_Error("Bad V_DrawBlock");
    }
#endif

    V_MarkRect(x, y, width, height);

    dest = screens[scrn] + y * SCREENPITCH + x;

    while (height--) {
        memcpy(dest, src, width);
        src += width;
        dest += SCREENPITCH;
    }
}


//
// V_Init
//
void V_FitScreens()
{
    V_FitScreensFor(SCREENWIDTH, SCREENHEIGHT);
}

void V_FitScreensFor(int width, int height)
{
    // (WIDE's at the least: the frames before NATIVE take what they did.)
    const std::size_t bytes = std::max<std::size_t>(
        static_cast<std::size_t>(ScreenPitchFor(width)) * height,
        static_cast<std::size_t>(ScreenPitchFor(WIDESCREENWIDTH)) * ORIGHEIGHT);
    if (bytes <= g_screenBytes)
        return;
    if (g_screenBlock)
        I_FreeLow(g_screenBlock);
    g_screenBlock = I_AllocLow(static_cast<int>(bytes * 4));
    g_screenBytes = bytes;
    for (int i = 0; i < 4; i++)
        screenBuffers[i] = g_screenBlock + i * bytes;
}

std::size_t V_ScreenBytes()
{
    return g_screenBytes;
}

void V_Init()
{
    // (The program's: the next game's are the same ones, cleared.)
    if (g_screenBlock)
        memset(g_screenBlock, 0, g_screenBytes * 4);
    else
        V_FitScreens();
    screenBuffers[4] = nullptr; // (the status bar's, a game's: ST_Init)
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_patchRemap, dirtybox);

} // namespace engine
