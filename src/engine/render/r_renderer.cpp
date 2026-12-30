// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/r_renderer.h"

#include "game/m_settings.h"
#include "platform/Platform.h"
#include "render/hw/hw_key.h"
#include "render/r_local.h"
#include "render/r_hw.h"
#include "render/r_main.h"
#include "render/r_state.h"
#include "render/v_video.h"

#include <algorithm>
#include <cstring>

namespace engine {

namespace {

// Doom's own renderer: draws into the indexed frame, so wipes and the 2D
// drawing need nothing from it. Or (VIEWSCALE above 1) into a view layer
// the backend shows under the frame, sharper: then the frame's window is
// the see-through key (the hardware's, its 2D kept off it, render/hw/
// hw_key), as over the hardware's scene.
class SoftwareRenderer final : public ViewRenderer
{
public:
    void beginFrame(bool /*draws*/) override { viewDrawn_ = false; }
    void drawView(player_t* player) override
    {
        R_RenderPlayerView(player);
        if (VIEWSCALE > 1)
            showLayer();
    }
    // The melt starts from the frame: the last view, in its window (each
    // VIEWSCALE-th pixel of the layer, which still holds it).
    void prepareWipe(player_t* /*player*/) override
    {
        if (VIEWSCALE <= 1 || !layerShown_)
            return;
        layerShown_ = false;
        const ViewBuffer& layer = R_ViewBuffer();
        const RenderView& view = R_View();
        for (int y = 0; y < view.frameheight; ++y) {
            const byte* from =
                layer.pixels + (view.viewwindowy + y * VIEWSCALE) * layer.pitch + view.viewwindowx;
            byte* to = screens[0] + (view.framey + y) * SCREENPITCH + view.framex;
            for (int x = 0; x < view.framewidth; ++x)
                to[x] = hw::g_keyRemap[from[x * VIEWSCALE]];
        }
    }
    const byte* wipeRemap() const override { return VIEWSCALE > 1 ? hw::g_keyRemap : nullptr; }
    void redrawUnderWipe(player_t* player) override
    {
        if (VIEWSCALE > 1 && viewDrawn_)
            drawView(player);
    }

    // This frame shows the layer (a view drawn in it).
    bool layerThisFrame() const { return VIEWSCALE > 1 && viewDrawn_; }

private:
    void showLayer()
    {
        const RenderView& view = R_View();
        for (int y = 0; y < view.frameheight; ++y)
            std::memset(screens[0] + (view.framey + y) * SCREENPITCH + view.framex, hw::g_key,
                        static_cast<std::size_t>(view.framewidth));
        const ViewBuffer& layer = R_ViewBuffer();
        platform::video().setViewLayer(layer.pixels, layer.pitch, hw::g_key);
        viewDrawn_ = true;
        layerShown_ = true;
    }

    bool viewDrawn_ = false;  // this frame's view drawn (in the layer)
    bool layerShown_ = false; // the last frame shown had it
};

SoftwareRenderer g_software;

template <typename F>
void forBoth(F&& f)
{
    f(static_cast<ViewRenderer&>(g_software));
    f(R_HardwareRenderer());
}

} // namespace

void R_InitRenderers()
{
    forBoth([](ViewRenderer& r) { r.init(); });
}

ViewRenderer& R_BeginFrame(bool viewShown)
{
    const bool hardware = viewShown && R_HardwareDraws() && R_HardwareReady();
    ViewRenderer& chosen = hardware ? R_HardwareRenderer() : g_software;
    forBoth([&chosen](ViewRenderer& r) { r.beginFrame(&r == &chosen); });
    return chosen;
}

void R_PrepareWipe(player_t* player)
{
    forBoth([player](ViewRenderer& r) { r.prepareWipe(player); });
}

void R_LevelFreed()
{
    forBoth([](ViewRenderer& r) { r.levelFreed(); });
}

void R_LevelLoaded()
{
    forBoth([](ViewRenderer& r) { r.levelLoaded(); });
    // (A level too big for the hardware is drawn in software, with DETAIL.)
    R_ApplyViewSettings();
}

void R_TextureChanged(int texture)
{
    forBoth([texture](ViewRenderer& r) { r.textureChanged(texture); });
}

ViewDrawer R_ViewDrawer()
{
    if (R_HardwareDraws())
        return ViewDrawer::Hardware;
    return R_HardwareTooBig() ? ViewDrawer::SoftwareForMemory : ViewDrawer::Software;
}

int R_SeeThroughIndex()
{
    return R_HardwareDraws() || VIEWSCALE > 1 ? R_HardwareKey() : -1;
}

namespace {

// R_DimFrame's: each colour to its dimmed one, and the black as dark laid over
// a view drawn by the hardware (the colour map's row: 0 full light, 31 the
// darkest, the one the launcher uses).
void makeDim(byte* dim)
{
    constexpr int kRow = 25;
    constexpr int kOpacity = 255 * kRow / 32;
    std::memcpy(dim, R_Data().colormaps + static_cast<std::size_t>(kRow) * 256, 256);
    R_HardwareDimScene(dim, kOpacity);
    // A view layer: darkened by the backend too (the key a see-through
    // shade over it).
    if (g_software.layerThisFrame()) {
        dim[hw::g_key] = dim[hw::g_shade] = static_cast<byte>(hw::g_shade);
        platform::video().setViewShade(hw::g_shade, kOpacity);
    }
}

} // namespace

void R_DimFrame(bool melting)
{
    byte dim[256];
    makeDim(dim);
    if (melting)
        return;
    byte* const frame = screens[0];
    for (int i = 0; i < SCREENPITCH * SCREENHEIGHT; ++i)
        frame[i] = dim[frame[i]];
}

void R_DimRows(int x, int y, int size, const int* lo, const int* hi)
{
    byte dim[256];
    makeDim(dim);
    for (int row = std::max(0, y); row < std::min(SCREENHEIGHT, y + size); ++row) {
        byte* const line = screens[0] + row * SCREENPITCH;
        const auto j = static_cast<std::size_t>(row - y);
        const int first = std::max(0, x + (lo ? lo[j] : 0));
        const int end = std::min(SCREENWIDTH, x + (hi ? hi[j] : size));
        for (int col = first; col < end; ++col)
            line[col] = dim[line[col]];
    }
}

void R_KeepGeometryOnly()
{
    R_HardwareGeometryOnly();
}

int R_KeptLevels(const std::string& game)
{
    return R_HardwareKeptLevels(game);
}

} // namespace engine
