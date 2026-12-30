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
//	Refresh/render internal state variables (global).
//
//-----------------------------------------------------------------------------


#pragma once

#include "play/p_level.h"
// Need data structure definitions.
#include "play/d_player.h"
#include "render/r_data.h"

namespace engine {


//
// Refresh internal data structures,
//  for rendering.
//

// The renderer's tables, built when the WAD is loaded (r_data, r_things,
// r_sky): texture heights, the light tables, the animation translations,
// the sprites, and the sky. The rest of the engine reads them through
// R_Data(); which tables they are does not change outside the code that
// builds them, which uses R_EditData(), as does the game loop when it picks
// a map's sky. Table contents stay writable: animated textures and flats
// cycle by rewriting the translation tables (p_spec).
struct RenderData
{
    fixed_t* textureheight = nullptr; // for texture pegging
    lighttable_t* colormaps = nullptr;
    int* flattranslation = nullptr; // for animation
    int* texturetranslation = nullptr;
    int firstspritelump = 0;
    spritedef_t* sprites = nullptr;
    int skytexture = 0;
    int skyflatnum = 0; // the dummy sky flat (also tested by projectiles)
};

namespace data_internal {
// Read it through R_Data(), change it through R_EditData().
extern RenderData g_data;
} // namespace data_internal

inline const RenderData& R_Data()
{
    return data_internal::g_data;
}

inline RenderData& R_EditData()
{
    return data_internal::g_data;
}

// The level's map data: see play/p_level.h (P_Level()).


//
// POV data: where the current frame is rendered from. Set up each frame by
// R_SetupFrame from the displayed player.
//
struct ViewState
{
    fixed_t x;
    fixed_t y;
    fixed_t z;
    angle_t angle;
    fixed_t cos; // finecosine/finesine of angle
    fixed_t sin;
    player_t* player;
    int extralight;              // bumped light from gun blasts
    lighttable_t* fixedcolormap; // non-null: fullbright/invulnerability
};

// The 3D view: the window on the screen it is drawn in, the camera for
// the frame being drawn, and a pending change of size. The renderer sets
// it (R_SetViewSize, R_ExecuteSetViewSize, R_SetupFrame) through
// R_EditView(); the rest of the engine reads it through R_View().
struct RenderView
{
    // The view's window in the frame, in its pixels: where the 2D around
    // it goes (the border, the status bar's space, the HUD), and the window
    // a backend shows a view drawn elsewhere in (the hardware's, a view
    // layer's). Its size: the whole width and height, detail aside.
    int framex = 0;
    int framey = 0;
    int framewidth = 0;
    int frameheight = 0;

    // View window, in the view buffer's pixels (r_draw.cpp: the frame's, or
    // VIEWSCALE times them in a view layer).
    int viewwidth = 0; // in columns drawn (half at low detail)
    int scaledviewwidth = 0;
    // The window's width on the classic 320 screen: what Doom's 90 degree
    // field of view spans. A widescreen view is wider and sees further to
    // the sides, at the same scale (R_ExecuteSetViewSize).
    int nonwidewidth = 0;
    int viewheight = 0;
    int viewwindowx = 0;
    int viewwindowy = 0;

    ViewState view{}; // the camera, set up for each frame
    fixed_t projection = 0;
    // The rows a unit spans at distance one, at full detail: the classic
    // screen's as many as the columns; SQUAREPIXELS's 1.2 times as many
    // (Doom's shape on square pixels).
    fixed_t yprojection = 0;
    bool setsizeneeded = false; // R_SetViewSize asked for a new size

    // The 3-screen display mode: ANG90 = left side, ANG270 = right.
    int viewangleoffset = 0;
};

namespace view_internal {
// Read it through R_View(), change it through R_EditView().
extern RenderView g_view;
} // namespace view_internal

inline const RenderView& R_View()
{
    return view_internal::g_view;
}

inline RenderView& R_EditView()
{
    return view_internal::g_view;
}


// ?

//extern fixed_t		finetangent[FINEANGLES/2];


// angle to line origin

// Segs count?


} // namespace engine
