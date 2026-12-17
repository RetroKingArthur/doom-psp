// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/r_renderer.h"

#include "game/m_settings.h"
#include "render/r_hw.h"
#include "render/r_main.h"
#include "render/r_state.h"
#include "render/v_video.h"

#include <cstring>

namespace engine {

namespace {

// Doom's own renderer: draws into the indexed frame, so wipes and the 2D
// drawing need nothing from it.
class SoftwareRenderer final : public ViewRenderer
{
public:
    void drawView(player_t* player) override { R_RenderPlayerView(player); }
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
    ViewRenderer& chosen = viewShown && R_HardwareDraws() ? R_HardwareRenderer() : g_software;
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
    R_SetViewSize(M_Settings().screenblocks, M_Settings().detailLevel);
}

void R_TextureChanged(int texture)
{
    forBoth([texture](ViewRenderer& r) { r.textureChanged(texture); });
}

int R_SeeThroughIndex()
{
    return R_HardwareDraws() ? R_HardwareKey() : -1;
}

void R_DimFrame(bool melting)
{
    // The colour map's row (0 full light, 31 darkest) the launcher uses, and
    // the black as dark laid over a view drawn by the hardware.
    constexpr int kRow = 25;
    constexpr int kOpacity = 255 * kRow / 32;
    byte dim[256];
    std::memcpy(dim, R_Data().colormaps + static_cast<std::size_t>(kRow) * 256, sizeof dim);
    R_HardwareDimScene(dim, kOpacity);
    if (melting)
        return;
    byte* const frame = screens[0];
    for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i)
        frame[i] = dim[frame[i]];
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
