// SPDX-License-Identifier: GPL-2.0-or-later
//
// Texture cache: pictures as the graphics hardware takes them.
//
// Converted images live in the zone as purgable blocks. Every image a scene
// uses is made static until the frame has been presented (the hardware
// reads it then), and becomes purgable again at the start of the next
// frame; a purged image is converted again when next needed.
//
#pragma once

#include "render/hw/hw_common.h"

namespace engine::hw {

struct CachedImage
{
    byte* block = nullptr; // zone block; the zone clears it when purged
    Texture3D texture;     // power-of-two image inside `block`
    int width = 0;         // meaningful texels
    int height = 0;
    int lockedScene = -1;
    bool changed = false; // its texture's pixels changed: convert again in place
};

// The game's textures, flats and sprites are known: none made yet.
void initImages();
// A wall texture's pixels changed: made again when next drawn.
void wallImageChanged(int tex);

// Each makes the picture if it must, and locks it for this scene.
const CachedImage* wallImage(int tex);
const CachedImage* skyForegroundImage(int tex); // (see hw_images.cpp)
const CachedImage* flatImageOf(int flat);
const CachedImage* flatImage(int pic); // as animated now
const CachedImage* spriteImage(int lump);

// A new scene starts: what it uses is locked anew.
void startSceneImages();
// The last scene has been presented: its pictures may be purged.
void unlockImages();

// What is made now, for the log: bytes, and a digest of the pixels
// (-imagehash: a change to how they are made checked to make the same).
std::size_t madeImageBytes();
std::uint32_t madeImageDigest();

} // namespace engine::hw
