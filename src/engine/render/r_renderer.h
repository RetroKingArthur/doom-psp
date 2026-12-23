// SPDX-License-Identifier: GPL-2.0-or-later
//
// The player's 3D view, and the two ways it is drawn: by the software
// renderer (Doom's own: r_main, r_bsp, r_segs, r_plane, r_things) or by the
// graphics hardware (r_hw). The game draws its view, and tells of levels
// and textures, through here: which renderer draws a frame is decided in
// R_BeginFrame and nowhere else.
//
#pragma once

#include "play/d_player.h"

#include <string>

namespace engine {

// One way of drawing the view. Both are told of what happens (init, each
// frame's start, levels, textures), as the setting can change the one that
// draws from a frame to the next; only the one chosen draws.
class ViewRenderer
{
public:
    ViewRenderer() = default;
    virtual ~ViewRenderer() = default;
    ViewRenderer(const ViewRenderer&) = delete;
    ViewRenderer& operator=(const ViewRenderer&) = delete;

    // The textures, sprites and palette are known (R_Init).
    virtual void init() {}
    // A level is loaded (P_SetupLevel).
    virtual void levelLoaded() {}
    // The level is about to be freed: what was made from it, too.
    virtual void levelFreed() {}
    // A wall texture's pixels changed (a fire sky).
    virtual void textureChanged(int /*texture*/) {}

    // A frame's drawing starts, before anything 2D is drawn in it; `draws`:
    // this renderer draws its view.
    virtual void beginFrame(bool /*draws*/) {}
    // Draws the view, its weapon included, as `player` sees it.
    virtual void drawView(player_t* player) = 0;

    // A screen wipe. Before it keeps the screen it starts from: the indexed
    // frame given its view, if this renderer drew the last one elsewhere.
    virtual void prepareWipe(player_t* /*player*/) {}
    // The colours of the screen the wipe starts from, remapped (256
    // entries) to lie over this renderer's view; null: as they are.
    virtual const byte* wipeRemap() const { return nullptr; }
    // A step of a wipe into this renderer's view, the indexed frame
    // melting over it: the view drawn again if it is drawn elsewhere.
    virtual void redrawUnderWipe(player_t* /*player*/) {}
};

// Called once by R_Init, after its tables are made.
void R_InitRenderers();

// Starts a frame and says which renderer draws it. `viewShown`: the frame
// shows the 3D view (a level, not its automap); without, the software
// renderer, which then draws nothing.
ViewRenderer& R_BeginFrame(bool viewShown);

// RENDERER: HARDWARE chosen, and the platform has graphics hardware (the
// host build has none: SOFTWARE).
bool R_HardwareChosen();

// What draws the view now (for the settings page): the hardware, chosen and
// drawing; the software renderer, chosen (or without the hardware: the host
// build); or the software renderer though the hardware is chosen, the
// level's geometry too big for the memory (a big map on a 32 MB PSP).
enum class ViewDrawer
{
    Software,
    Hardware,
    SoftwareForMemory,
};
ViewDrawer R_ViewDrawer();

// Told to both renderers (see ViewRenderer).
void R_PrepareWipe(player_t* player);
void R_LevelLoaded();
void R_LevelFreed();
void R_TextureChanged(int texture);

// The palette index that is see-through in the frame while the view is
// drawn behind it (the hardware's), or -1: the view is in the frame.
int R_SeeThroughIndex();

// Dims all the frame shows so far, the view included, as the launcher dims
// its background: for a page drawn over the game. `melting`: in a screen
// wipe, whose screens are dimmed already (only a view behind them is left).
void R_DimFrame(bool melting);
// The same in a square of the frame (`size` across, its top left at x, y),
// or, with lo and hi (`size` each), its rows' columns [lo, hi) only (the
// circle in it): for what is drawn over the view there.
void R_DimRows(int x, int y, int size, const int* lo, const int* hi);

// Preparing the cache (-precache): from now on a level loaded only has its
// geometry built and kept for the hardware, whatever the setting; nothing
// else is made ready.
void R_KeepGeometryOnly();
// How many of a game's levels (its cache folder, DC_SetGame) have their
// geometry kept, readable by this build: the launcher's GAME DETAILS.
int R_KeptLevels(const std::string& game);

} // namespace engine
