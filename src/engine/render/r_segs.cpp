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
//	All the clipping: columns, horizontal spans, sky columns.
//
//-----------------------------------------------------------------------------


#include <cstdlib>

#include "platform/Platform.h"
#include "sys/i_system.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "core/doomstat.h"

#include "render/r_boom.h"
#include "render/r_local.h"
#include "render/r_sky.h"
#include "render/r_internal.h"
#include "play/p_rules.h"

namespace engine {


// OPTIMIZE: closed two sided lines as single sided

// True if any of the segs textures might be visible.
static boolean segtextured;

// False if the back side is the same plane.
static boolean markfloor;
static boolean markceiling;

static boolean maskedtexture;
static int toptexture;
static int bottomtexture;
static int midtexture;


angle_t rw_normalangle;
// angle to line origin
int rw_angle1;

//
// regular wall
//
static int rw_x;
static int rw_stopx;
static angle_t rw_centerangle;
static fixed_t rw_offset;
fixed_t rw_distance;
static fixed_t rw_scale;
static fixed_t rw_scalestep;
static fixed_t rw_midtexturemid;
static fixed_t rw_toptexturemid;
static fixed_t rw_bottomtexturemid;

static int worldtop;
static int worldbottom;
static int worldhigh;
static int worldlow;

static fixed_t pixhigh;
static fixed_t pixlow;
static fixed_t pixhighstep;
static fixed_t pixlowstep;

static fixed_t topfrac;
static fixed_t topstep;

static fixed_t bottomfrac;
static fixed_t bottomstep;


lighttable_t** walllights;

static short* maskedtexturecol;


// The colormap the wall being drawn has: its sector's (an ID24 tint) or
// the view's (Boom's 242).
static const lighttable_t* wallColormap = nullptr;

//
// R_RenderMaskedSegRange
//
void R_RenderMaskedSegRange(drawseg_t* ds, int x1, int x2)
{
    unsigned index;
    column_t* col;
    int lightnum;
    int texnum;

    // Calculate light table.
    // Use different light tables
    //   for horizontal / vertical / diagonal. Diagonal?
    // OPTIMIZE: get rid of LIGHTSEGSHIFT globally
    curline = ds->curline;
    frontsector = curline->frontsector;
    backsector = curline->backsector;
    wallColormap = R_SectorColormap(frontsector);
    texnum = R_Data().texturetranslation[curline->sidedef->midtexture];

    lightnum = (frontsector->lightlevel >> LIGHTSEGSHIFT) + R_View().view.extralight;

    if (curline->v1->y == curline->v2->y)
        lightnum--;
    else if (curline->v1->x == curline->v2->x)
        lightnum++;

    if (lightnum < 0)
        walllights = scalelight[0];
    else if (lightnum >= LIGHTLEVELS)
        walllights = scalelight[LIGHTLEVELS - 1];
    else
        walllights = scalelight[lightnum];

    maskedtexturecol = ds->maskedtexturecol;

    rw_scalestep = ds->scalestep;
    spryscale = ds->scale1 + (x1 - ds->x1) * rw_scalestep;
    mfloorclip = ds->sprbottomclip;
    mceilingclip = ds->sprtopclip;

    // find positioning
    if (curline->linedef->flags & ML_DONTPEGBOTTOM) {
        dc.texturemid = frontsector->floorheight > backsector->floorheight
                            ? frontsector->floorheight
                            : backsector->floorheight;
        dc.texturemid = dc.texturemid + R_Data().textureheight[texnum] - R_View().view.z;
    } else {
        dc.texturemid = frontsector->ceilingheight < backsector->ceilingheight
                            ? frontsector->ceilingheight
                            : backsector->ceilingheight;
        dc.texturemid = dc.texturemid - R_View().view.z;
    }
    dc.texturemid += curline->sidedef->rowoffset;

    if (R_View().view.fixedcolormap)
        dc.colormap = R_View().view.fixedcolormap;

    // Boom's translucent middle texture (260).
    if (P_Rules().boom && curline->linedef->translucent) {
        dc.tranmap = R_TranMap(curline->linedef->tranlump);
        colfunc = basecolfunc == R_DrawColumnLow ? R_DrawTLColumnLow : R_DrawTLColumn;
    }

    // draw the columns
    for (dc.x = x1; dc.x <= x2; dc.x++) {
        // calculate lighting
        if (maskedtexturecol[dc.x] != MAXSHORT) {
            if (!R_View().view.fixedcolormap) {
                index = spryscale >> LIGHTSCALESHIFT;

                if (index >= MAXLIGHTSCALE)
                    index = MAXLIGHTSCALE - 1;

                lighttable_t* lit = walllights[index];
                if (viewdistance.fadeFar) [[unlikely]]
                    lit = R_FadeLight(lit, FixedDiv(R_View().projection, spryscale));
                dc.colormap = R_Rebase(lit, wallColormap, R_Data().colormaps);
            }

            sprtopscreen = centeryfrac - FixedMul(dc.texturemid, spryscale);
            dc.iscale = 0xffffffffu / (unsigned)spryscale;

            // draw the texture
            col = R_GetMaskedColumn(texnum, maskedtexturecol[dc.x]);

            R_DrawMaskedColumn(col);
            maskedtexturecol[dc.x] = MAXSHORT;
        }
        spryscale += rw_scalestep;
    }
    colfunc = basecolfunc;
}


//
// R_RenderSegLoop
// Draws zero, one, or two textures (and possibly a masked
//  texture) for walls.
// Can draw or mark the starting pixel of floor and ceiling
//  textures.
// CALLED: CORE LOOPING ROUTINE.
//
constexpr auto HEIGHTBITS = 12;
constexpr auto HEIGHTUNIT = (1 << HEIGHTBITS);

static void R_RenderSegLoop()
{
    // (HW TEST SAMPLE's parts: walls, the columns' work; wallimage, finding
    // a column's texture; wallspan, drawing it.)
    const platform::PhaseScope phase(platform::Phase::Walls);
    angle_t angle;
    unsigned index;
    int yl;
    int yh;
    int mid;
    fixed_t texturecolumn;
    int top;
    int bottom;

    //texturecolumn = 0;				// shut up compiler warning

    for (; rw_x < rw_stopx; rw_x++) {
        // mark floor / ceiling areas
        yl = (topfrac + HEIGHTUNIT - 1) >> HEIGHTBITS;

        // no space above wall?
        if (yl < ceilingclip[rw_x] + 1)
            yl = ceilingclip[rw_x] + 1;

        if (markceiling) {
            top = ceilingclip[rw_x] + 1;
            bottom = yl - 1;

            if (bottom >= floorclip[rw_x])
                bottom = floorclip[rw_x] - 1;

            if (top <= bottom) {
                ceilingplane->top[rw_x + 1] = top;
                ceilingplane->bottom[rw_x + 1] = bottom;
            }
        }

        yh = bottomfrac >> HEIGHTBITS;

        if (yh >= floorclip[rw_x])
            yh = floorclip[rw_x] - 1;

        if (markfloor) {
            top = yh + 1;
            bottom = floorclip[rw_x] - 1;
            if (top <= ceilingclip[rw_x])
                top = ceilingclip[rw_x] + 1;
            if (top <= bottom) {
                floorplane->top[rw_x + 1] = top;
                floorplane->bottom[rw_x + 1] = bottom;
            }
        }

        // The tiers' rows first, the clips as they leave them (the bottom
        // tier's against the ceiling clip the top tier set): the texture
        // column, light and scale only for a column that draws something,
        // or keeps its column for a masked texture. (A distant two-sided
        // line often covers no rows of its tiers.)
        int topMid = 0, bottomMid = 0;
        bool drawMid = false, drawTop = false, drawBottom = false;
        if (midtexture) {
            drawMid = yl <= yh;
        } else {
            if (toptexture) {
                // top wall
                mid = pixhigh >> HEIGHTBITS;
                pixhigh += pixhighstep;

                if (mid >= floorclip[rw_x])
                    mid = floorclip[rw_x] - 1;

                drawTop = mid >= yl;
                topMid = mid;
                ceilingclip[rw_x] = drawTop ? mid : yl - 1;
            } else {
                // no top wall
                if (markceiling)
                    ceilingclip[rw_x] = yl - 1;
            }

            if (bottomtexture) {
                // bottom wall
                mid = (pixlow + HEIGHTUNIT - 1) >> HEIGHTBITS;
                pixlow += pixlowstep;

                // no space above wall?
                if (mid <= ceilingclip[rw_x])
                    mid = ceilingclip[rw_x] + 1;

                drawBottom = mid <= yh;
                bottomMid = mid;
                floorclip[rw_x] = drawBottom ? mid : yh + 1;
            } else {
                // no bottom wall
                if (markfloor)
                    floorclip[rw_x] = yh + 1;
            }
        }

        // texturecolumn and lighting are independent of wall tiers
        if (segtextured && (drawMid || drawTop || drawBottom || maskedtexture)) {
            // calculate texture offset
            angle = (rw_centerangle + xtoviewangle[rw_x]) >> ANGLETOFINESHIFT;
            // Looking almost along a wall, the angle can pass the tangent
            // table's end; in id's tables finesine came next in memory, and
            // that is what DOS Doom read there.
            const fixed_t tangent =
                angle < FINEANGLES / 2 ? finetangent[angle] : finesine[angle - FINEANGLES / 2];
            texturecolumn = rw_offset - FixedMul(tangent, rw_distance);
            texturecolumn >>= FRACBITS;
            if (drawMid || drawTop || drawBottom) {
                // calculate lighting
                index = rw_scale >> LIGHTSCALESHIFT;

                if (index >= MAXLIGHTSCALE)
                    index = MAXLIGHTSCALE - 1;

                lighttable_t* lit = walllights[index];
                if (viewdistance.fadeFar) [[unlikely]]
                    lit = R_FadeLight(lit, FixedDiv(R_View().projection, rw_scale));
                dc.colormap = R_Rebase(lit, wallColormap, R_Data().colormaps);
                dc.x = rw_x;
                dc.iscale = 0xffffffffu / (unsigned)rw_scale;
            }
        }

        // draw the wall tiers
        if (midtexture) {
            // single sided line
            if (drawMid) {
                dc.yl = yl;
                dc.yh = yh;
                dc.texturemid = rw_midtexturemid;
                dc.texheight = R_Data().textureheight[midtexture] >> FRACBITS;
                platform::setPhase(platform::Phase::WallImage);
                dc.source = R_GetColumn(midtexture, texturecolumn);
                platform::setPhase(platform::Phase::WallSpan);
                colfunc();
                platform::setPhase(platform::Phase::Walls);
            }
            ceilingclip[rw_x] = R_View().viewheight;
            floorclip[rw_x] = -1;
        } else {
            if (drawTop) {
                dc.yl = yl;
                dc.yh = topMid;
                dc.texturemid = rw_toptexturemid;
                dc.texheight = R_Data().textureheight[toptexture] >> FRACBITS;
                platform::setPhase(platform::Phase::WallImage);
                dc.source = R_GetColumn(toptexture, texturecolumn);
                platform::setPhase(platform::Phase::WallSpan);
                colfunc();
                platform::setPhase(platform::Phase::Walls);
            }
            if (drawBottom) {
                dc.yl = bottomMid;
                dc.yh = yh;
                dc.texturemid = rw_bottomtexturemid;
                dc.texheight = R_Data().textureheight[bottomtexture] >> FRACBITS;
                platform::setPhase(platform::Phase::WallImage);
                dc.source = R_GetColumn(bottomtexture, texturecolumn);
                platform::setPhase(platform::Phase::WallSpan);
                colfunc();
                platform::setPhase(platform::Phase::Walls);
            }

            if (maskedtexture) {
                // save texturecol
                //  for backdrawing of masked mid texture
                maskedtexturecol[rw_x] = texturecolumn;
            }
        }

        rw_scale += rw_scalestep;
        topfrac += topstep;
        bottomfrac += bottomstep;
    }
}


//
// R_StoreWallRange
// A wall segment will be drawn
//  between start and stop pixels (inclusive).
//
void R_StoreWallRange(int start, int stop)
{
    fixed_t hyp;
    fixed_t sineval;
    angle_t distangle, offsetangle;
    fixed_t vtop;
    int lightnum;

    // don't overflow and crash (the original games drop the wall; Boom
    // maps have more room)
    if (ds_p == drawsegs + R_DrawSegCapacity()) {
        if (!P_Rules().boom)
            return;
        R_GrowDrawSegs();
    }
    // Room for this wall's openings (the original games overran them).
    R_ReserveOpenings(static_cast<std::size_t>(stop - start + 1) * 3);

#ifdef RANGECHECK
    if (start >= R_View().viewwidth || start > stop)
        I_Error("Bad R_RenderWallRange: %i to %i", start, stop);
#endif

    sidedef = curline->sidedef;
    linedef = curline->linedef;

    // mark the segment as visible for auto map
    linedef->flags |= ML_MAPPED;

    // calculate rw_distance for scale calculation
    rw_normalangle = curline->angle + ANG90;
    offsetangle = abs(static_cast<int>(rw_normalangle - rw_angle1));

    if (offsetangle > ANG90)
        offsetangle = ANG90;

    distangle = ANG90 - offsetangle;
    hyp = R_PointToDist(curline->v1->x, curline->v1->y);
    sineval = finesine[distangle >> ANGLETOFINESHIFT];
    rw_distance = FixedMul(hyp, sineval);


    ds_p->x1 = rw_x = start;
    ds_p->x2 = stop;
    ds_p->curline = curline;
    rw_stopx = stop + 1;

    // calculate scale at both ends and step
    ds_p->scale1 = rw_scale = R_ScaleFromGlobalAngle(R_View().view.angle + xtoviewangle[start]);

    if (stop > start) {
        ds_p->scale2 = R_ScaleFromGlobalAngle(R_View().view.angle + xtoviewangle[stop]);
        ds_p->scalestep = rw_scalestep = (ds_p->scale2 - rw_scale) / (stop - start);
    } else {
        // UNUSED: try to fix the stretched line bug
        ds_p->scale2 = ds_p->scale1;
    }

    // calculate texture boundaries
    //  and decide if floor / ceiling marks are needed
    wallColormap = R_SectorColormap(frontsector);
    worldtop = frontsector->ceilingheight - R_View().view.z;
    worldbottom = frontsector->floorheight - R_View().view.z;

    midtexture = toptexture = bottomtexture = maskedtexture = false;
    ds_p->maskedtexturecol = nullptr;

    if (!backsector) {
        // single sided line
        midtexture = R_Data().texturetranslation[sidedef->midtexture];
        // a single sided line is terminal, so it must mark ends
        markfloor = markceiling = true;
        if (linedef->flags & ML_DONTPEGBOTTOM) {
            vtop = frontsector->floorheight + R_Data().textureheight[sidedef->midtexture];
            // bottom of texture at bottom
            rw_midtexturemid = vtop - R_View().view.z;
        } else {
            // top of texture at top
            rw_midtexturemid = worldtop;
        }
        rw_midtexturemid += sidedef->rowoffset;

        ds_p->silhouette = SIL_BOTH;
        ds_p->sprtopclip = screenheightarray;
        ds_p->sprbottomclip = negonearray;
        ds_p->bsilheight = MAXINT;
        ds_p->tsilheight = MININT;
    } else {
        // two sided line
        ds_p->sprtopclip = ds_p->sprbottomclip = nullptr;
        ds_p->silhouette = 0;

        if (frontsector->floorheight > backsector->floorheight) {
            ds_p->silhouette = SIL_BOTTOM;
            ds_p->bsilheight = frontsector->floorheight;
        } else if (backsector->floorheight > R_View().view.z) {
            ds_p->silhouette = SIL_BOTTOM;
            ds_p->bsilheight = MAXINT;
            // ds_p->sprbottomclip = negonearray;
        }

        if (frontsector->ceilingheight < backsector->ceilingheight) {
            ds_p->silhouette |= SIL_TOP;
            ds_p->tsilheight = frontsector->ceilingheight;
        } else if (backsector->ceilingheight < R_View().view.z) {
            ds_p->silhouette |= SIL_TOP;
            ds_p->tsilheight = MININT;
            // ds_p->sprtopclip = screenheightarray;
        }

        if (backsector->ceilingheight <= frontsector->floorheight) {
            ds_p->sprbottomclip = negonearray;
            ds_p->bsilheight = MAXINT;
            ds_p->silhouette |= SIL_BOTTOM;
        }

        if (backsector->floorheight >= frontsector->ceilingheight) {
            ds_p->sprtopclip = screenheightarray;
            ds_p->tsilheight = MININT;
            ds_p->silhouette |= SIL_TOP;
        }

        worldhigh = backsector->ceilingheight - R_View().view.z;
        worldlow = backsector->floorheight - R_View().view.z;

        // hack to allow height changes in outdoor areas
        if (frontsector->ceilingpic == R_Data().skyflatnum &&
            backsector->ceilingpic == R_Data().skyflatnum) {
            worldtop = worldhigh;
        }


        // (Boom: also where scrolling, deep water or floor light differ;
        // never on the original games' maps.)
        if (worldlow != worldbottom || backsector->floorpic != frontsector->floorpic ||
            backsector->lightlevel != frontsector->lightlevel ||
            backsector->floor_xoffs != frontsector->floor_xoffs ||
            backsector->floor_yoffs != frontsector->floor_yoffs || frontsector->heightsec != -1 ||
            backsector->floorlightsec != frontsector->floorlightsec ||
            backsector->tint != frontsector->tint ||
            backsector->floor_rotation != frontsector->floor_rotation ||
            backsector->floorsky != frontsector->floorsky) {
            markfloor = true;
        } else {
            // same plane on both sides
            markfloor = false;
        }


        if (worldhigh != worldtop || backsector->ceilingpic != frontsector->ceilingpic ||
            backsector->lightlevel != frontsector->lightlevel ||
            backsector->ceiling_xoffs != frontsector->ceiling_xoffs ||
            backsector->ceiling_yoffs != frontsector->ceiling_yoffs ||
            frontsector->heightsec != -1 ||
            backsector->ceilinglightsec != frontsector->ceilinglightsec ||
            backsector->skyline != frontsector->skyline || backsector->tint != frontsector->tint ||
            backsector->ceiling_rotation != frontsector->ceiling_rotation ||
            backsector->ceilingsky != frontsector->ceilingsky) {
            markceiling = true;
        } else {
            // same plane on both sides
            markceiling = false;
        }

        if (backsector->ceilingheight <= frontsector->floorheight ||
            backsector->floorheight >= frontsector->ceilingheight) {
            // closed door
            markceiling = markfloor = true;
        }


        if (worldhigh < worldtop) {
            // top texture
            toptexture = R_Data().texturetranslation[sidedef->toptexture];
            if (linedef->flags & ML_DONTPEGTOP) {
                // top of texture at top
                rw_toptexturemid = worldtop;
            } else {
                vtop = backsector->ceilingheight + R_Data().textureheight[sidedef->toptexture];

                // bottom of texture
                rw_toptexturemid = vtop - R_View().view.z;
            }
        }
        if (worldlow > worldbottom) {
            // bottom texture
            bottomtexture = R_Data().texturetranslation[sidedef->bottomtexture];

            if (linedef->flags & ML_DONTPEGBOTTOM) {
                // bottom of texture at bottom
                // top of texture at top
                rw_bottomtexturemid = worldtop;
            } else // top of texture at top
                rw_bottomtexturemid = worldlow;
        }
        rw_toptexturemid += sidedef->rowoffset;
        rw_bottomtexturemid += sidedef->rowoffset;

        // allocate space for masked texture tables
        if (sidedef->midtexture) {
            // masked midtexture
            maskedtexture = true;
            ds_p->maskedtexturecol = maskedtexturecol = lastopening - rw_x;
            lastopening += rw_stopx - rw_x;
        }
    }

    // calculate rw_offset (only needed for textured lines)
    segtextured = midtexture | toptexture | bottomtexture | maskedtexture;

    if (segtextured) {
        offsetangle = rw_normalangle - rw_angle1;

        if (offsetangle > ANG180)
            offsetangle = -offsetangle;

        if (offsetangle > ANG90)
            offsetangle = ANG90;

        sineval = finesine[offsetangle >> ANGLETOFINESHIFT];
        rw_offset = FixedMul(hyp, sineval);

        if (rw_normalangle - rw_angle1 < ANG180)
            rw_offset = -rw_offset;

        rw_offset += sidedef->textureoffset + curline->offset;
        rw_centerangle = ANG90 + R_View().view.angle - rw_normalangle;

        // calculate light table
        //  use different light tables
        //  for horizontal / vertical / diagonal
        // OPTIMIZE: get rid of LIGHTSEGSHIFT globally
        if (!R_View().view.fixedcolormap) {
            lightnum = (frontsector->lightlevel >> LIGHTSEGSHIFT) + R_View().view.extralight;

            if (curline->v1->y == curline->v2->y)
                lightnum--;
            else if (curline->v1->x == curline->v2->x)
                lightnum++;

            if (lightnum < 0)
                walllights = scalelight[0];
            else if (lightnum >= LIGHTLEVELS)
                walllights = scalelight[LIGHTLEVELS - 1];
            else
                walllights = scalelight[lightnum];
        }
    }

    // if a floor / ceiling plane is on the wrong side
    //  of the view plane, it is definitely invisible
    //  and doesn't need to be marked.


    if (frontsector->floorheight >= R_View().view.z) {
        // above view plane
        markfloor = false;
    }

    if (frontsector->ceilingheight <= R_View().view.z &&
        frontsector->ceilingpic != R_Data().skyflatnum) {
        // below view plane
        markceiling = false;
    }


    // calculate incremental stepping values for texture edges
    worldtop >>= 4;
    worldbottom >>= 4;

    topstep = -FixedMul(rw_scalestep, worldtop);
    topfrac = (centeryfrac >> 4) - FixedMul(worldtop, rw_scale);

    bottomstep = -FixedMul(rw_scalestep, worldbottom);
    bottomfrac = (centeryfrac >> 4) - FixedMul(worldbottom, rw_scale);

    if (backsector) {
        worldhigh >>= 4;
        worldlow >>= 4;

        if (worldhigh < worldtop) {
            pixhigh = (centeryfrac >> 4) - FixedMul(worldhigh, rw_scale);
            pixhighstep = -FixedMul(rw_scalestep, worldhigh);
        }

        if (worldlow > worldbottom) {
            pixlow = (centeryfrac >> 4) - FixedMul(worldlow, rw_scale);
            pixlowstep = -FixedMul(rw_scalestep, worldlow);
        }
    }

    // render it
    if (markceiling)
        ceilingplane = R_CheckPlane(ceilingplane, rw_x, rw_stopx - 1);

    if (markfloor)
        floorplane = R_CheckPlane(floorplane, rw_x, rw_stopx - 1);

    R_RenderSegLoop();


    // save sprite clipping info
    if (((ds_p->silhouette & SIL_TOP) || maskedtexture) && !ds_p->sprtopclip) {
        memcpy(lastopening, ceilingclip + start, 2 * (rw_stopx - start));
        ds_p->sprtopclip = lastopening - start;
        lastopening += rw_stopx - start;
    }

    if (((ds_p->silhouette & SIL_BOTTOM) || maskedtexture) && !ds_p->sprbottomclip) {
        memcpy(lastopening, floorclip + start, 2 * (rw_stopx - start));
        ds_p->sprbottomclip = lastopening - start;
        lastopening += rw_stopx - start;
    }

    if (maskedtexture && !(ds_p->silhouette & SIL_TOP)) {
        ds_p->silhouette |= SIL_TOP;
        ds_p->tsilheight = MININT;
    }
    if (maskedtexture && !(ds_p->silhouette & SIL_BOTTOM)) {
        ds_p->silhouette |= SIL_BOTTOM;
        ds_p->bsilheight = MAXINT;
    }
    ds_p++;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(worldbottom, walllights, rw_distance, rw_normalangle, rw_angle1, bottomfrac, bottomstep,
         midtexture, pixlowstep, toptexture, markceiling, pixhighstep, segtextured, rw_scalestep,
         wallColormap, bottomtexture, maskedtexture, rw_centerangle, maskedtexturecol,
         rw_midtexturemid, rw_toptexturemid, rw_bottomtexturemid, rw_x, pixlow, pixhigh, topfrac,
         topstep, rw_scale, rw_stopx, worldlow, worldtop, markfloor, rw_offset, worldhigh);

} // namespace engine
