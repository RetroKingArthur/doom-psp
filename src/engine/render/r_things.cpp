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
//	Refresh of things, i.e. objects represented by sprites.
//
//-----------------------------------------------------------------------------


#include <cstdio>
#include <cstdlib>
#include <cstring>


#include "platform/Platform.h"
#include "core/doomdef.h"
#include "core/per_game.h"
#include "core/m_swap.h"

#include "sys/i_system.h"
#include "core/z_zone.h"
#include "wad/w_wad.h"

#include "render/r_local.h"
#include "render/r_boom.h"

#include "core/doomstat.h"
#include "render/r_internal.h"
#include "render/r_interp.h"
#include "game/d_options.h"
#include "play/p_rules.h"

#include <algorithm>
#include <vector>

namespace engine {


// File-private functions used before their definition.
static void R_SortVisSprites();


constexpr auto MINZ = (FRACUNIT * 4);
constexpr auto BASEYCENTER = 100;

//void R_DrawColumn ();
//void R_DrawFuzzColumn ();


struct maskdraw_t
{
    int x1;
    int x2;

    int column;
    int topclip;
    int bottomclip;
};


//
// Sprite rotation 0 is facing the viewer,
//  rotation 1 is one angle turn CLOCKWISE around the axis.
// This is not the same as the angle,
//  which increases counter clockwise (protractor).
// There was a lot of stuff grabbed wrong, so I changed it...
//
fixed_t pspritescale;
fixed_t pspriteiscale;
fixed_t pspriteyscale;
fixed_t pspriteyiscale;

static lighttable_t** spritelights;

// constant arrays
//  used for psprite clipping and initializing clipping
short negonearray[MAXSCREENWIDTH];
short screenheightarray[MAXSCREENWIDTH];


//
// INITIALIZATION FUNCTIONS
//

// variables used to look up
//  and range check thing_t sprites patches
int numsprites;

static spriteframe_t sprtemp[29];
static int maxframe;
static const char* spritename;


//
// R_InstallSpriteLump
// Local function for R_InitSprites.
//
static void R_InstallSpriteLump(int lump, unsigned frame, unsigned rotation, boolean flipped)
{
    int r;

    if (frame >= 29 || rotation > 8)
        I_Error("R_InstallSpriteLump: "
                "Bad frame characters in lump %i",
                lump);

    if ((int)frame > maxframe)
        maxframe = frame;

    // Lumps come last-loaded first (R_InitSpriteDefs): a rotation already
    // filled is a later WAD's replacement, and stays (Boom's rule; the
    // original game failed on any duplicate).
    if (rotation == 0) {
        // the lump is used for every rotation not yet filled
        for (r = 0; r < 8; r++) {
            if (sprtemp[frame].lump[r] == -1) {
                sprtemp[frame].lump[r] = lump - R_Data().firstspritelump;
                sprtemp[frame].flip[r] = (byte)flipped;
                sprtemp[frame].rotate = false;
            }
        }
        return;
    }

    // the lump is only used for one rotation (make it 0 based)
    rotation--;
    if (sprtemp[frame].lump[rotation] != -1)
        return;
    sprtemp[frame].rotate = true;
    sprtemp[frame].lump[rotation] = lump - R_Data().firstspritelump;
    sprtemp[frame].flip[rotation] = (byte)flipped;
}


//
// R_InitSpriteDefs
// Pass a null terminated list of sprite names
//  (4 chars exactly) to be used.
// Builds the sprite rotation matrixes to account
//  for horizontally flipped sprites.
// Will report an error if the lumps are inconsistant.
// Only called at startup.
//
// Sprite lump names are 4 characters for the actor,
//  a letter for the frame, and a number for the rotation.
// A sprite that is flippable will have an additional
//  letter/number appended.
// The rotation character can be 0 to signify no rotations.
//
static void R_InitSpriteDefs(const char* const* namelist)
{
    const char* const* check;
    int i;
    int l;
    int frame;
    int rotation;
    int start;
    int end;
    int patched;

    // The sprite table's names (a patch's DSDHacked sprites may leave
    // gaps: nameless sprites have no pictures).
    (void)check;
    numsprites = numsprnames;

    if (!numsprites)
        return;

    R_EditData().sprites = Z_NewArray<spritedef_t>(numsprites, PU_STATIC);

    start = R_Data().firstspritelump - 1;
    end = lastspritelump + 1;

    // scan all the lump names for each of the names,
    //  noting the highest frame letter.
    // Only the first 4 characters (the sprite name) are compared.
    for (i = 0; i < numsprites; i++) {
        spritename = namelist[i];
        memset(sprtemp, -1, sizeof(sprtemp));

        maxframe = -1;

        // scan the lumps,
        //  filling in the frames for whatever is found
        for (l = end - 1; l > start && spritename; l--) { // last-loaded first: R_InstallSpriteLump
            if (std::memcmp(lumpinfo[l].name, namelist[i], 4) == 0) {
                frame = lumpinfo[l].name[4] - 'A';
                rotation = lumpinfo[l].name[5] - '0';

                if (D_Options().modifiedgame)
                    patched = W_GetNumForName(lumpinfo[l].name);
                else
                    patched = l;

                R_InstallSpriteLump(patched, frame, rotation, false);

                if (lumpinfo[l].name[6]) {
                    frame = lumpinfo[l].name[6] - 'A';
                    rotation = lumpinfo[l].name[7] - '0';
                    R_InstallSpriteLump(l, frame, rotation, true);
                }
            }
        }

        // check the frames that were found for completeness
        if (maxframe == -1) {
            R_Data().sprites[i].numframes = 0;
            continue;
        }

        maxframe++;

        for (frame = 0; frame < maxframe; frame++) {
            switch ((int)sprtemp[frame].rotate) {
            case -1:
                // No rotations were found for that frame at all: as the
                // MBF21 ports, a frame with nothing to draw (Crispy and
                // Brutal's PUNS has B to M), not the end of the game.
                I_Printf("R_InitSprites: no patches found for %s frame %c: drawn as nothing\n",
                         namelist[i], frame + 'A');
                break;

            case 0:
                // only the first rotation is needed
                break;

            case 1:
                // must have all 8 frames
                for (rotation = 0; rotation < 8; rotation++)
                    if (sprtemp[frame].lump[rotation] == -1)
                        I_Error("R_InitSprites: Sprite %s frame %c "
                                "is missing rotations",
                                namelist[i], frame + 'A');
                break;
            }
        }

        // allocate space for the frames present and copy sprtemp to it
        R_Data().sprites[i].numframes = maxframe;
        R_Data().sprites[i].spriteframes = Z_NewArray<spriteframe_t>(maxframe, PU_STATIC);
        memcpy(R_Data().sprites[i].spriteframes, sprtemp, maxframe * sizeof(spriteframe_t));
    }
}


//
// GAME FUNCTIONS
//
// The original games' MAXVISSPRITES; Boom maps get as many as they need.
static std::vector<vissprite_t> g_vissprites(MAXVISSPRITES);
static vissprite_t* vissprites = g_vissprites.data();
static vissprite_t* vissprite_p;


//
// R_InitSprites
// Called at program start.
//
void R_InitSprites(const char* const* namelist)
{
    int i;

    for (i = 0; i < MAXSCREENWIDTH; i++) {
        negonearray[i] = -1;
    }

    R_InitSpriteDefs(namelist);
}


//
// R_ClearSprites
// Called at frame start.
//
void R_ClearSprites()
{
    vissprite_p = vissprites;
}


//
// R_NewVisSprite
//
static vissprite_t overflowsprite;

static vissprite_t* R_NewVisSprite()
{
    if (vissprite_p == vissprites + g_vissprites.size()) {
        if (!P_Rules().boom)
            return &overflowsprite;
        const std::size_t used = g_vissprites.size();
        g_vissprites.resize(used * 2);
        vissprites = g_vissprites.data();
        vissprite_p = vissprites + used;
    }

    vissprite_p++;
    return vissprite_p - 1;
}


//
// R_DrawMaskedColumn
// Used for sprites and masked mid textures.
// Masked means: partly transparent, i.e. stored
//  in posts/runs of opaque pixels.
//
short* mfloorclip;
short* mceilingclip;

fixed_t spryscale;
fixed_t sprtopscreen;

void R_DrawMaskedColumn(column_t* column)
{
    int topscreen;
    int bottomscreen;
    fixed_t basetexturemid;

    basetexturemid = dc.texturemid;

    for (; !column->isEnd();) {
        // calculate unclipped screen coordinates
        //  for post
        topscreen = sprtopscreen + spryscale * column->topdelta;
        bottomscreen = topscreen + spryscale * column->length;

        dc.yl = (topscreen + FRACUNIT - 1) >> FRACBITS;
        dc.yh = (bottomscreen - 1) >> FRACBITS;

        if (dc.yh >= mfloorclip[dc.x])
            dc.yh = mfloorclip[dc.x] - 1;
        if (dc.yl <= mceilingclip[dc.x])
            dc.yl = mceilingclip[dc.x] + 1;

        if (dc.yl <= dc.yh) {
            dc.source = column->pixels();
            dc.texheight = 0; // a post: drawn rows stay inside it
            dc.texturemid = basetexturemid - (column->topdelta << FRACBITS);

            // Fixed-point rounding can put the first row a fraction above the
            // post, so the drawer would read source[-1 & 127]: a byte outside
            // the post. Vanilla showed whatever memory was there (it differs
            // between machines); start one row lower instead.
            while (dc.yl <= dc.yh && dc.texturemid + (dc.yl - centery) * dc.iscale < 0)
                dc.yl++;

            // Drawn by either R_DrawColumn
            //  or (SHADOW) R_DrawFuzzColumn.
            colfunc();
        }
        column = column->next();
    }

    dc.texturemid = basetexturemid;
}


//
// R_DrawVisSprite
//  mfloorclip and mceilingclip should also be set.
//
static void R_DrawVisSprite(vissprite_t* vis, int x1, int x2)
{
    const platform::PhaseScope phase(platform::Phase::SpriteDraw); // (HW TEST SAMPLE's)
    column_t* column;
    int texturecolumn;
    fixed_t frac;
    patch_t* patch;


    patch = W_CacheLumpNumAs<patch_t>(vis->patch + R_Data().firstspritelump, PU_CACHE);

    dc.colormap = vis->colormap;

    if (!dc.colormap) {
        // nullptr colormap = shadow draw
        colfunc = fuzzcolfunc;
    } else if (vis->tranmap != -2) {
        dc.tranmap = R_TranMap(vis->tranmap);
        colfunc = basecolfunc == R_DrawColumnLow ? R_DrawTLColumnLow : R_DrawTLColumn;
    } else if (vis->translation) {
        colfunc = transcolfunc;
        dc.translation = const_cast<byte*>(vis->translation);
    }

    // (SQUAREPIXELS: its rows' scale, not its columns'.)
    dc.iscale = SQUAREPIXELS ? FixedDiv(FRACUNIT, vis->scale) : abs(vis->xiscale) >> detailshift;
    dc.texturemid = vis->texturemid;
    frac = vis->startfrac;
    spryscale = vis->scale;
    sprtopscreen = centeryfrac - FixedMul(dc.texturemid, spryscale);

    for (dc.x = vis->x1; dc.x <= vis->x2; dc.x++, frac += vis->xiscale) {
        texturecolumn = frac >> FRACBITS;
#ifdef RANGECHECK
        if (texturecolumn < 0 || texturecolumn >= SHORT(patch->width))
            I_Error("R_DrawSpriteRange: bad texturecolumn");
#endif
        column = patch->column(texturecolumn);
        R_DrawMaskedColumn(column);
    }

    colfunc = basecolfunc;
}


ThingPicture R_ThingPicture(const mobj_t* thing, const InterpPlace& place)
{
    constexpr ThingPicture kNone{-1, false};
    // No picture (MBF's TNT1, a patch's new frames): nothing to draw.
    if (static_cast<unsigned>(thing->sprite) >= static_cast<unsigned>(numsprites))
        return kNone;
    const spritedef_t& def = R_Data().sprites[thing->sprite];
    if ((thing->frame & FF_FRAMEMASK) >= def.numframes)
        return kNone;
    const spriteframe_t& frame = def.spriteframes[thing->frame & FF_FRAMEMASK];
    if (frame.rotate < 0)
        return kNone; // (a frame the WADs have no picture for)
    unsigned rot = 0; // a single rotation for all views
    if (frame.rotate) {
        // choose a different rotation based on player view
        const angle_t ang = R_PointToAngle(place.x, place.y);
        rot = (ang - place.angle + static_cast<unsigned>(ANG45 / 2) * 9) >> 29;
    }
    return {frame.lump[rot], frame.flip[rot] != 0};
}


//
// R_ProjectSprite
// Generates a vissprite for a thing
//  if it might be visible.
//
static void R_ProjectSprite(mobj_t* thing)
{
    fixed_t tr_x;
    fixed_t tr_y;

    fixed_t gxt;
    fixed_t gyt;

    fixed_t tx;
    fixed_t tz;

    fixed_t xscale;

    int x1;
    int x2;

    int lump;
    boolean flip;

    int index;

    vissprite_t* vis;

    fixed_t iscale;

    if (R_InterpHidden(thing))
        return; // (your own, the view predicted elsewhere)
    // (Between tics, FRAME RATE 60: part way along the last tic's move.)
    const InterpPlace place = R_InterpThing(thing);

    // transform the origin point
    tr_x = place.x - R_View().view.x;
    tr_y = place.y - R_View().view.y;

    gxt = FixedMul(tr_x, R_View().view.cos);
    gyt = -FixedMul(tr_y, R_View().view.sin);

    tz = gxt - gyt;

    // thing is behind view plane?
    if (tz < MINZ)
        return;

    xscale = FixedDiv(R_View().projection, tz);

    gxt = -FixedMul(tr_x, R_View().view.sin);
    gyt = FixedMul(tr_y, R_View().view.cos);
    tx = -(gyt + gxt);

    // too far off the side?
    if (abs(tx) > (tz << 2))
        return;

    // decide which patch to use for sprite relative to player
    const ThingPicture picture = R_ThingPicture(thing, place);
    if (picture.lump < 0)
        return;
    lump = picture.lump;
    flip = picture.flip;

    // calculate edges of the shape
    tx -= spriteoffset[lump];
    x1 = (centerxfrac + FixedMul(tx, xscale)) >> FRACBITS;

    // off the right side?
    if (x1 > R_View().viewwidth)
        return;

    tx += spritewidth[lump];
    x2 = ((centerxfrac + FixedMul(tx, xscale)) >> FRACBITS) - 1;

    // off the left side
    if (x2 < 0)
        return;

    // store information in a vissprite
    vis = R_NewVisSprite();
    vis->mobjflags = thing->flags;
    vis->translation = R_ThingTranslation(thing);
    vis->tranmap = thing->state->tranmap >= 0        ? thing->state->tranmap
                   : (thing->flags & MF_TRANSLUCENT) ? -1
                                                     : -2;
    // (Its rows': SQUAREPIXELS's 1.2 times its columns'.)
    vis->scale = SQUAREPIXELS ? FixedDiv(R_View().yprojection, tz) : xscale << detailshift;
    vis->gx = place.x;
    vis->gy = place.y;
    vis->gz = place.z;
    vis->gzt = place.z + spritetopoffset[lump];
    vis->texturemid = vis->gzt - R_View().view.z;
    vis->x1 = x1 < 0 ? 0 : x1;
    vis->x2 = x2 >= R_View().viewwidth ? R_View().viewwidth - 1 : x2;
    iscale = FixedDiv(FRACUNIT, xscale);

    if (flip) {
        vis->startfrac = spritewidth[lump] - 1;
        vis->xiscale = -iscale;
    } else {
        vis->startfrac = 0;
        vis->xiscale = iscale;
    }

    if (vis->x1 > x1)
        vis->startfrac += vis->xiscale * (vis->x1 - x1);
    vis->patch = lump;

    // get light level
    if (thing->flags & MF_SHADOW) {
        // shadow draw
        vis->colormap = nullptr;
    } else if (R_View().view.fixedcolormap) {
        // fixed map
        vis->colormap = R_View().view.fixedcolormap;
    } else if (thing->frame & FF_FULLBRIGHT) {
        // full bright (its sector's colormap: an ID24 tint, or the view's)
        vis->colormap = R_Rebase(R_Data().colormaps, R_SectorColormap(thing->subsector->sector),
                                 R_Data().colormaps);
    }

    else {
        // diminished light
        index = SQUAREPIXELS ? vis->scale >> LIGHTSCALESHIFT
                             : xscale >> (LIGHTSCALESHIFT - detailshift);

        if (index >= MAXLIGHTSCALE)
            index = MAXLIGHTSCALE - 1;

        lighttable_t* lit = spritelights[index];
        if (viewdistance.fadeFar) [[unlikely]]
            lit = R_FadeLight(lit, tz);
        vis->colormap =
            R_Rebase(lit, R_SectorColormap(thing->subsector->sector), R_Data().colormaps);
    }
}


//
// R_AddSprites
// During BSP traversal, this adds sprites by sector.
//
void R_AddSprites(sector_t* sec, int lightlevel)
{
    mobj_t* thing;
    int lightnum;

    // BSP is traversed by subsector.
    // A sector might have been split into several
    //  subsectors during BSP building.
    // Thus we check whether its already added.
    if (sec->validcount == R_ValidCount())
        return;

    // Well, now it will be done.
    sec->validcount = R_ValidCount();

    lightnum = (lightlevel >> LIGHTSEGSHIFT) + R_View().view.extralight;

    if (lightnum < 0)
        spritelights = scalelight[0];
    else if (lightnum >= LIGHTLEVELS)
        spritelights = scalelight[LIGHTLEVELS - 1];
    else
        spritelights = scalelight[lightnum];

    // Handle all things in sector.
    for (thing = sec->thinglist; thing; thing = thing->snext)
        R_ProjectSprite(thing);
}


//
// R_DrawPSprite
//
static void R_DrawPSprite(pspdef_t* psp)
{
    fixed_t tx;
    int x1;
    int x2;
    spritedef_t* sprdef;
    spriteframe_t* sprframe;
    int lump;
    boolean flip;
    vissprite_t* vis;
    vissprite_t avis;

    // decide which patch to use
#ifdef RANGECHECK
    if ((unsigned)psp->state->sprite >= numsprites)
        I_Error("R_ProjectSprite: invalid sprite number %i ", psp->state->sprite);
#endif
    if (static_cast<unsigned>(psp->state->sprite) >= static_cast<unsigned>(numsprites))
        return;
    sprdef = &R_Data().sprites[psp->state->sprite];
    if ((psp->state->frame & FF_FRAMEMASK) >= sprdef->numframes)
        return; // no picture
    sprframe = &sprdef->spriteframes[psp->state->frame & FF_FRAMEMASK];
    if (sprframe->rotate < 0)
        return; // (a frame the WADs have no picture for)

    lump = sprframe->lump[0];
    flip = (boolean)sprframe->flip[0];

    // Where (between tics, FRAME RATE 60: part way along the last tic's bob).
    fixed_t sx = psp->sx;
    fixed_t sy = psp->sy;
    R_InterpPSprite(R_View().view.player, static_cast<int>(psp - R_View().view.player->psprites),
                    sx, sy);

    // calculate edges of the shape
    tx = sx - 160 * FRACUNIT;

    tx -= spriteoffset[lump];
    x1 = (centerxfrac + FixedMul(tx, pspritescale)) >> FRACBITS;

    // off the right side
    if (x1 > R_View().viewwidth)
        return;

    tx += spritewidth[lump];
    x2 = ((centerxfrac + FixedMul(tx, pspritescale)) >> FRACBITS) - 1;

    // off the left side
    if (x2 < 0)
        return;

    // store information in a vissprite
    vis = &avis;
    vis->mobjflags = 0;
    vis->translation = nullptr;
    vis->tranmap = psp->state->tranmap >= 0 ? psp->state->tranmap : -2;
    vis->texturemid = (BASEYCENTER << FRACBITS) + FRACUNIT / 2 - (sy - spritetopoffset[lump]);
    vis->x1 = x1 < 0 ? 0 : x1;
    vis->x2 = x2 >= R_View().viewwidth ? R_View().viewwidth - 1 : x2;
    vis->scale = pspriteyscale << detailshift;

    if (flip) {
        vis->xiscale = -pspriteiscale;
        vis->startfrac = spritewidth[lump] - 1;
    } else {
        vis->xiscale = pspriteiscale;
        vis->startfrac = 0;
    }

    if (vis->x1 > x1)
        vis->startfrac += vis->xiscale * (vis->x1 - x1);

    vis->patch = lump;

    if (R_View().view.player->powers[pw_invisibility] > 4 * 32 ||
        R_View().view.player->powers[pw_invisibility] & 8) {
        // shadow draw
        vis->colormap = nullptr;
    } else if (R_View().view.fixedcolormap) {
        // fixed color
        vis->colormap = R_View().view.fixedcolormap;
    } else {
        // full bright or local light, in the colormap of the player's
        // sector
        const lighttable_t* colormap =
            R_SectorColormap(R_View().view.player->mo->subsector->sector);
        vis->colormap =
            R_Rebase(psp->state->frame & FF_FULLBRIGHT ? R_Data().colormaps
                                                       : spritelights[MAXLIGHTSCALE - 1],
                     colormap, R_Data().colormaps);
    }

    R_DrawVisSprite(vis, vis->x1, vis->x2);
}


//
// R_DrawPlayerSprites
//
void R_DrawPlayerSprites()
{
    int i;
    int lightnum;
    pspdef_t* psp;

    // get light level
    lightnum = (R_View().view.player->mo->subsector->sector->lightlevel >> LIGHTSEGSHIFT) +
               R_View().view.extralight;

    if (lightnum < 0)
        spritelights = scalelight[0];
    else if (lightnum >= LIGHTLEVELS)
        spritelights = scalelight[LIGHTLEVELS - 1];
    else
        spritelights = scalelight[lightnum];

    // clip to screen bounds
    mfloorclip = screenheightarray;
    mceilingclip = negonearray;

    // add all active psprites
    for (i = 0, psp = R_View().view.player->psprites; i < NUMPSPRITES; i++, psp++) {
        if (psp->state)
            R_DrawPSprite(psp);
    }
}


//
// R_SortVisSprites
//
static vissprite_t vsprsortedhead;


static void R_SortVisSprites()
{
    // Farthest (smallest scale) first, sprites of one scale in the order
    // they were found: the order the original's selection sort made (it
    // took the first smallest each time), sorted in n log n steps, not n
    // squared (a room of a thousand monsters was half a million a frame).
    // The place in the list is part of the key, so no two are equal.
    struct Key
    {
        fixed_t scale;
        int index;
    };
    static std::vector<Key> keys;
    PER_GAME(keys);
    const int count = static_cast<int>(vissprite_p - vissprites);
    vsprsortedhead.next = vsprsortedhead.prev = &vsprsortedhead;
    keys.clear();
    for (int i = 0; i < count; ++i)
        keys.push_back({vissprites[i].scale, i});
    std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) {
        return a.scale != b.scale ? a.scale < b.scale : a.index < b.index;
    });
    for (const Key& key : keys) {
        vissprite_t* best = &vissprites[key.index];
        best->next = &vsprsortedhead;
        best->prev = vsprsortedhead.prev;
        vsprsortedhead.prev->next = best;
        vsprsortedhead.prev = best;
    }
}


//
// R_DrawSprite
//
static void R_DrawSprite(vissprite_t* spr)
{
    const platform::PhaseScope phase(platform::Phase::SpriteClip); // (HW TEST SAMPLE's)
    drawseg_t* ds;
    short clipbot[MAXSCREENWIDTH];
    short cliptop[MAXSCREENWIDTH];
    int x;
    int r1;
    int r2;
    fixed_t scale;
    fixed_t lowscale;
    int silhouette;

    for (x = spr->x1; x <= spr->x2; x++)
        clipbot[x] = cliptop[x] = -2;

    // Scan drawsegs from end to start for obscuring segs.
    // The first drawseg that has a greater scale
    //  is the clip seg.
    for (ds = ds_p - 1; ds >= drawsegs; ds--) {
        // determine if the drawseg obscures the sprite
        if (ds->x1 > spr->x2 || ds->x2 < spr->x1 || (!ds->silhouette && !ds->maskedtexturecol)) {
            // does not cover sprite
            continue;
        }

        r1 = ds->x1 < spr->x1 ? spr->x1 : ds->x1;
        r2 = ds->x2 > spr->x2 ? spr->x2 : ds->x2;

        if (ds->scale1 > ds->scale2) {
            lowscale = ds->scale2;
            scale = ds->scale1;
        } else {
            lowscale = ds->scale1;
            scale = ds->scale2;
        }

        if (scale < spr->scale ||
            (lowscale < spr->scale && !R_PointOnSegSide(spr->gx, spr->gy, ds->curline))) {
            // masked mid texture?
            if (ds->maskedtexturecol)
                R_RenderMaskedSegRange(ds, r1, r2);
            // seg is behind sprite
            continue;
        }


        // clip this piece of the sprite
        silhouette = ds->silhouette;

        if (spr->gz >= ds->bsilheight)
            silhouette &= ~SIL_BOTTOM;

        if (spr->gzt <= ds->tsilheight)
            silhouette &= ~SIL_TOP;

        if (silhouette == 1) {
            // bottom sil
            for (x = r1; x <= r2; x++)
                if (clipbot[x] == -2)
                    clipbot[x] = ds->sprbottomclip[x];
        } else if (silhouette == 2) {
            // top sil
            for (x = r1; x <= r2; x++)
                if (cliptop[x] == -2)
                    cliptop[x] = ds->sprtopclip[x];
        } else if (silhouette == 3) {
            // both
            for (x = r1; x <= r2; x++) {
                if (clipbot[x] == -2)
                    clipbot[x] = ds->sprbottomclip[x];
                if (cliptop[x] == -2)
                    cliptop[x] = ds->sprtopclip[x];
            }
        }
    }

    // all clipping has been performed, so draw the sprite

    // check for unclipped columns
    for (x = spr->x1; x <= spr->x2; x++) {
        if (clipbot[x] == -2)
            clipbot[x] = R_View().viewheight;

        if (cliptop[x] == -2)
            cliptop[x] = -1;
    }

    mfloorclip = clipbot;
    mceilingclip = cliptop;
    R_DrawVisSprite(spr, spr->x1, spr->x2);
}


//
// R_DrawMasked
//
void R_DrawMasked()
{
    vissprite_t* spr;
    drawseg_t* ds;

    R_SortVisSprites();

    if (vissprite_p > vissprites) {
        // draw all vissprites back to front
        for (spr = vsprsortedhead.next; spr != &vsprsortedhead; spr = spr->next) {
            R_DrawSprite(spr);
        }
    }

    // render any remaining masked mid textures
    platform::setPhase(platform::Phase::MaskedWalls); // (HW TEST SAMPLE's)
    for (ds = ds_p - 1; ds >= drawsegs; ds--)
        if (ds->maskedtexturecol)
            R_RenderMaskedSegRange(ds, ds->x1, ds->x2);
    platform::setPhase(platform::Phase::Sprites);

    // draw the psprites on top of everything
    //  but does not draw on side views
    if (!R_View().viewangleoffset)
        R_DrawPlayerSprites();
}

// A game's, gone with it (core/per_game.h).
PER_GAME(pspriteyscale, pspriteyiscale);
PER_GAME(mfloorclip, numsprites, negonearray, mceilingclip, pspritescale, sprtopscreen,
         pspriteiscale, screenheightarray, spryscale, spritename, spritelights, overflowsprite,
         vsprsortedhead, sprtemp, maxframe);
PER_GAME_REMADE([] {
    std::vector<vissprite_t>(MAXVISSPRITES).swap(g_vissprites);
    vissprites = g_vissprites.data();
    vissprite_p = nullptr;
});

} // namespace engine
