// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/hw/hw_sky.h"
#include "core/per_game.h"

#include "render/hw/hw_images.h"
#include "render/hw/hw_scene.h"
#include "play/p_play.h"
#include "play/p_spec.h"
#include "render/r_boom.h"
#include "render/r_internal.h"
#include "render/r_sky.h"
#include "play/p_rules.h"

#include <array>

namespace engine::hw {

namespace {

// Boom's sky transfer the main sky is (the map's first), or -1.
int g_skyLine = -1;

// The main sky's texture when it is a flat's (ID24's flatmapping, on levels
// showing no other), or -1: the level's.
int g_skyTexture = -1;

int mainSkyKey()
{
    if (g_skyLine >= 0 && P_Rules().boom)
        return g_skyLine + 1;
    return g_skyTexture >= 0 ? -(g_skyTexture + 1) : 0;
}

// This frame's other skies: their keys, by mark (1 to 15).
std::array<int, 16> g_otherSkies;
int g_otherSkyCount = 0;

void drawSkyLayer(const CachedImage* image, angle_t skyangle, bool flip, const SkyLayer& layer,
                  int mark)
{
    const auto tw = static_cast<float>(image->texture.width);
    const auto th = static_cast<float>(image->texture.height);
    // Sky columns: 1024 per full turn (ANGLETOSKYSHIFT), decreasing to the
    // right; the left edge of the view is its half angle (45 degrees on the
    // classic screen) left of the view angle (mirrored, increasing). A layer
    // scrolls by its offset and takes xscale texture columns per sky column.
    const angle_t left = skyangle + xtoviewangle[0] +
                         (static_cast<angle_t>(layer.xoffset) << (ANGLETOSKYSHIFT - FRACBITS));
    const auto leftColumn = static_cast<float>((flip ? ~left : left) >> ANGLETOSKYSHIFT);
    const float xscale = toFloat(layer.xscale);
    // Rows: texturemid at the view centre, scaled like the software sky
    // (pspriteyiscale: NATIVE's square pixels take 1.2 times as many rows;
    // by the width alone, the taller view began above the texture's top and
    // the chip wrapped its bottom, the mountains, over it).
    const float scale = toFloat(pspriteyiscale) * toFloat(layer.yscale);
    const float centre = static_cast<float>(R_View().viewheight) / 2;
    const float mid = toFloat(layer.mid + layer.yoffset);
    const float top = mid - centre * scale;
    const float bottom = mid + (static_cast<float>(R_View().viewheight) - centre) * scale;
    // Columns as the software sky's: each screen column its own angle
    // (xtoviewangle, not even across the view: one straight stretch showed
    // the mountains another shape, NATIVE's wide view most), followed in
    // kStrips straight pieces (within a pixel).
    constexpr int kStrips = 32;
    const int width = R_View().viewwidth;
    platform::BackgroundStop stops[kStrips + 1];
    for (int i = 0; i <= kStrips; ++i) {
        const int x = width * i / kStrips;
        const float turned = static_cast<float>(xtoviewangle[0] - xtoviewangle[x]) /
                             static_cast<float>(1u << ANGLETOSKYSHIFT);
        const float column = flip ? leftColumn + turned : leftColumn - turned;
        stops[i] = {static_cast<float>(x) / static_cast<float>(width), column * xscale / tw};
    }
    g_frame.renderer->drawBackground(image->texture, stops, kStrips + 1, top / th, bottom / th,
                                     layer.masked, mark);
}

// Draws the sky `key` names (see skyKeyOf); mark: only where its surfaces
// show (0: the main sky, everywhere).
void drawSkyOf(int key, int mark)
{
    if (key > 0) {
        const SkyTransfer sky = R_SkyTransfer(key - 1);
        const SkyLayer layer{sky.texture, sky.rowOffset - 28 * FRACUNIT, 0, 0, FRACUNIT, FRACUNIT,
                             false};
        drawSkyLayer(wallImage(sky.texture),
                     R_View().view.angle + static_cast<angle_t>(sky.columnOffset), sky.flip, layer,
                     mark);
        return;
    }
    SkyLayer layers[2];
    const int count = R_SkyLayers(key < 0 ? -key - 1 : R_Data().skytexture, layers);
    for (int i = 0; i < count; ++i)
        drawSkyLayer(layers[i].masked ? skyForegroundImage(layers[i].texture)
                                      : wallImage(layers[i].texture),
                     R_View().view.angle, false, layers[i], mark);
}


} // namespace

void startSkies()
{
    g_otherSkyCount = 0;
}

void chooseMainSky()
{
    g_skyLine = -1;
    for (const sector_t& sector : P_Level().sectors)
        if (sector.skyline >= 0 && sector.ceilingpic == R_Data().skyflatnum) {
            g_skyLine = sector.skyline;
            break;
        }
    // A flat's sky (ID24) when no sector shows the level's.
    g_skyTexture = -1;
    bool levelSky = false;
    for (const sector_t& sector : P_Level().sectors) {
        if (sector.ceilingpic != R_Data().skyflatnum && sector.floorpic != R_Data().skyflatnum)
            continue;
        const int sky = sector.ceilingsky >= 0 ? sector.ceilingsky : sector.floorsky;
        if (sky < 0)
            levelSky = true;
        else if (g_skyTexture < 0)
            g_skyTexture = sky;
    }
    if (levelSky)
        g_skyTexture = -1;
}

int skyKeyOf(const sector_t* real, const sector_t* seen, bool ceiling)
{
    if (P_Rules().boom && real->skyline >= 0)
        return real->skyline + 1;
    const int texture = ceiling ? seen->ceilingsky : seen->floorsky;
    return texture >= 0 ? -(texture + 1) : 0;
}

int skyMark(int key)
{
    // (DRAW DISTANCE: the main sky marked as the others are, drawn only
    // where its surfaces show: past the view's end, black.)
    if (key == mainSkyKey() && g_frame.drawDistance2 == 0)
        return 0;
    for (int i = 1; i <= g_otherSkyCount; ++i)
        if (g_otherSkies[i] == key)
            return i;
    if (g_otherSkyCount == 15)
        return 0;
    g_otherSkies[++g_otherSkyCount] = key;
    return g_otherSkyCount;
}

void drawSky()
{
    if (g_frame.drawDistance2 != 0)
        return; // (DRAW DISTANCE: by its mark, with the others: skyMark)
    drawSkyOf(mainSkyKey(), 0);
}

void drawOtherSkies()
{
    for (int mark = 1; mark <= g_otherSkyCount; ++mark)
        drawSkyOf(g_otherSkies[mark], mark);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_otherSkies, g_skyTexture, g_otherSkyCount, g_skyLine);

} // namespace engine::hw
