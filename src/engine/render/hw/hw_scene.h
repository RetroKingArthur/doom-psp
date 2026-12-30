// SPDX-License-Identifier: GPL-2.0-or-later
//
// A frame's scene: the level as the view sees it, walked front to back,
// what is hidden left out, lit, and handed to platform::Renderer3D.
//
#pragma once

#include "play/d_player.h"
#include "render/hw/hw_common.h"
#include "render/r_local.h"

namespace engine::hw {

struct Frame
{
    platform::Renderer3D* renderer = nullptr;
    float ex = 0, ey = 0, ez = 0; // eye
    // Above every ceiling: where sky ceilings are drawn, and their walls go
    // up to (drawSeg), so that a sky is as high as the software renderer's.
    float skyTop = 0;
    float fx = 0, fy = 0; // forward
    float rx = 0, ry = 0; // right
    int extralight = 0;
    const byte* fixedRemap = nullptr;     // fixed colormap (light amp, invulnerability)
    const byte* remap = nullptr;          // the subsector being drawn's (see colormapRemap)
    std::uint32_t fade = 0;               // its colormap's fade colour (see fadeColor), 0: black
    const sector_t* realSector = nullptr; // the subsector's own sector (not as seen)
    // GRAPHICS: DRAW DISTANCE, this frame: how far the walk goes, squared
    // (0: all the way).
    float drawDistance2 = 0;
    // The renderer lights by distance itself (Renderer3D::lightsByDistance):
    // polygons white, their light given by setLight.
    bool gpuLight = false;
    // Walls and floors drawn from vertices the renderer keeps
    // (Renderer3D::keepsVertices, with gpuLight).
    bool keep = false;
};

extern Frame g_frame;

// The palette is known (HW TEST's plain floors take a grey of it).
void initScene();

// The scene: the hardware-drawn part of the view.
void drawScene(player_t* player);

// Lets the vertices kept for the level's walls and floors go (before its
// geometry is: a level's end).
void releaseKeptGeometry();

// Half the view's width as an angle: 45 degrees on the classic screen,
// more in widescreen (the same scale, a wider view).
angle_t viewHalfAngle();

} // namespace engine::hw
