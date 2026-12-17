// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/r_renderer.h"

#include "render/r_hw.h"
#include "render/r_main.h"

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
}

void R_TextureChanged(int texture)
{
    forBoth([texture](ViewRenderer& r) { r.textureChanged(texture); });
}

int R_SeeThroughIndex()
{
    return R_HardwareDraws() ? R_HardwareKey() : -1;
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
