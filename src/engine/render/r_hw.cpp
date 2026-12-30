// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hardware rendering of the 3D view: HardwareRenderer, what the game draws
// through (r_renderer.h). Its parts are in render/hw (hw_common.h lists
// them). See r_hw.h.
//
#include "sys/i_system.h"
#include "game/d_main.h"
#include "render/r_hw.h"
#include "game/g_session.h"
#include "core/per_game.h"

#include "render/hw/hw_geocache.h"
#include "render/hw/hw_images.h"
#include "render/hw/hw_key.h"
#include "render/hw/hw_scene.h"
#include "render/hw/hw_sky.h"
#include "core/m_argv.h"
#include "core/z_zone.h"
#include "game/d_synclog.h"
#include "game/m_settings.h"
#include "play/p_play.h"
#include "play/p_spec.h"
#include "render/r_draw.h"
#include "render/r_internal.h"
#include "render/r_local.h"
#include "render/v_video.h"
#include "sys/i_busy.h"
#include "sys/i_video.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace engine {

using namespace hw;

namespace {

// A level's images are prepared as it loads while the zone keeps this much
// free or cached: room for the level's play and the images each frame
// locks.
constexpr int kPrepareRoom = 4 * 1024 * 1024;

// How dark the weapon's shade is (partial invisibility), of 255: as the
// spectres' in the scene.
constexpr int kSpectreOpacity = 0x60;

// The weapon was drawn with the shade this frame.
bool g_shadeDrawn = false;

// The indexed frame's view window holds the key (a scene was drawn).
bool g_frameHasScene = false;
// The shade index's opacity in the frame (its weapon's partial
// invisibility, the minimap's dimmed round): -1, none. Kept for a wipe's
// steps, which show that frame over scenes drawn again (redrawUnderWipe):
// told again each step, else the screen shows the shade's own colour, a
// light one (the minimap white while a level melted in).
int g_shadeOpacity = -1;

void useShade(int opacity)
{
    g_shadeOpacity = opacity;
    platform::renderer3d()->setShadeIndex(g_shade, opacity);
}
// Levels loaded so far, and the one the last scene showed.
int g_levelLoads = 0;
int g_sceneLevel = -1;

// The hardware's side of ViewRenderer (r_renderer.h).
class HardwareRenderer final : public ViewRenderer
{
public:
    // Picks the see-through index and sizes the caches.
    void init() override;
    // Builds the level's geometry and its first images.
    void levelLoaded() override;
    // Its geometry and scene memory let go (they may be in the zone).
    void levelFreed() override;
    // The texture's image is converted again when next drawn.
    void textureChanged(int texture) override;

    // Keeps the see-through index out of the frame's 2D drawing (HUD
    // patches, weapon sprites) when this draws the view; lets go of the
    // last scene's images either way.
    void beginFrame(bool draws) override;
    // The scene by the hardware, then the weapon sprites in software.
    void drawView(player_t* player) override;

    // The last frame's view, if it was a scene: drawn in software into the
    // indexed frame, or black after a level change.
    void prepareWipe(player_t* player) override;
    // The see-through index to its twin: the screen melting away was drawn
    // without care for it.
    const byte* wipeRemap() const override { return g_keyRemap; }
    void redrawUnderWipe(player_t* player) override;
};

} // namespace

ViewRenderer& R_HardwareRenderer()
{
    static HardwareRenderer renderer;
    return renderer;
}

// The 3D renderer's scene memory where it takes it from the game (a 32 MB
// PSP's: 1.4 MB): from the zone while the hardware draws a level, given back
// with it, so a level drawn in software has it for the cache. (A game's:
// the zone goes with it.)
void* g_sceneBlock = nullptr;
constexpr int kSceneReserve = 512 * 1024; // (left to the level after it)

bool takeSceneMemory()
{
    platform::Renderer3D* const renderer = platform::renderer3d();
    const std::size_t bytes = renderer ? renderer->sceneMemoryBytes() : 0;
    if (!bytes || g_sceneBlock)
        return true;
    g_sceneBlock = Z_TryMalloc(static_cast<int>(bytes) + 64, kSceneReserve);
    if (!g_sceneBlock) {
        I_Printf("hw: no room in the zone for the scene's %zu KiB: drawn in software\n",
                 bytes / 1024);
        return false;
    }
    const auto at = (reinterpret_cast<std::uintptr_t>(g_sceneBlock) + 63) & ~std::uintptr_t{63};
    renderer->setSceneMemory(reinterpret_cast<void*>(at));
    I_Printf("hw: the scene's %zu KiB taken from the zone\n", bytes / 1024);
    return true;
}

void giveSceneMemory()
{
    if (!g_sceneBlock)
        return;
    platform::renderer3d()->setSceneMemory(nullptr); // (once the chip is done with it)
    Z_Free(g_sceneBlock);
    g_sceneBlock = nullptr;
}

// This level drawn in software after all (as one too big for the memory).
void drawInSoftware()
{
    giveSceneMemory();
    releaseGeometry();
    g_geometryTooBig = true;
}

// A memory saver (Z_AddRelief), when the zone is full: the level's
// geometry freed, the level drawn in software as one too big for the memory
// (the next level tries the hardware again). Not while a frame is drawn or
// the geometry built: they read it.
bool relieveGeometry()
{
    if (!g_geometryValid || g_geometryTooBig || D_Drawing())
        return false;
    drawInSoftware();
    I_Printf("memory saver: the level's geometry let go, the level drawn in software\n");
    return true;
}

void HardwareRenderer::levelFreed()
{
    giveSceneMemory();
    releaseGeometry();
}

void HardwareRenderer::init()
{
    chooseTransparentIndex();
    initScene();
    initImages();
    Z_AddRelief(20, relieveGeometry); // (after the SoundFont's: it slows the game)
}

int R_HardwareKeptLevels(const std::string& game)
{
    return keptGeometries(game);
}

void HardwareRenderer::textureChanged(int texture)
{
    wallImageChanged(texture);
}

static bool g_geometryOnly = false; // (R_KeepGeometryOnly)

void R_HardwareGeometryOnly()
{
    g_geometryOnly = true;
}

void HardwareRenderer::levelLoaded()
{
    ++g_levelLoads;
    g_geometryValid = false;
    g_geometryTooBig = false;
    if (g_geometryOnly) {
        if (platform::renderer3d())
            buildGeometry();
        return;
    }
    if (!R_HardwareChosen())
        return;
    // Now, while the level loads, rather than on the first frame drawn in
    // hardware (after the screen wipe, where it showed as a pause): the
    // level geometry, and the images of the walls, floors and things there
    // at the start.
    auto& clock = platform::system();
    const std::uint64_t start = clock.microseconds();
    buildGeometry();
    if (!g_geometryTooBig && !takeSceneMemory())
        drawInSoftware();
    if (g_geometryTooBig)
        return;

    chooseMainSky();

    std::vector<char> textures(R_TextureCount());
    for (const side_t& side : P_Level().sides)
        for (int tex : {side.toptexture, side.midtexture, side.bottomtexture})
            textures[tex] = 1;
    P_MarkAnimatedTextures(textures);
    textures[R_Data().skytexture] = 1;
    std::vector<char> flats(R_FlatCount());
    for (const sector_t& sector : P_Level().sectors)
        flats[sector.floorpic] = flats[sector.ceilingpic] = 1;
    P_MarkAnimatedFlats(flats);

    const std::uint64_t imagesStart = clock.microseconds();
    // Each kind's time and Memory Stick reads (the log's breakdown).
    struct Part
    {
        int images = 0;
        std::uint64_t micros = 0;
        std::uint32_t reads = 0;
        std::uint64_t bytes = 0;
    };
    Part parts[3]; // walls, flats, sprites
    std::uint64_t partStart = imagesStart;
    WadReadStats partReads = W_ReadStats();
    auto endPart = [&](Part& part) {
        const std::uint64_t now = clock.microseconds();
        const WadReadStats reads = W_ReadStats();
        part.micros = now - partStart;
        part.reads = reads.reads - partReads.reads;
        part.bytes = reads.bytes - partReads.bytes;
        partStart = now;
        partReads = reads;
    };
    // Prepared while the zone has room, kept cached (not locked: the first
    // frame locks what it draws), so a small zone (the PSP-1000's 13 MB)
    // is not filled before the level plays: the rest are made as they
    // come into view, and the cache gives way to what the level needs.
    auto room = []() { return Z_FreeMemory() >= kPrepareRoom; };
    int images = 0;
    for (int tex = 1; tex < static_cast<int>(textures.size()) && room(); ++tex)
        if (textures[tex]) {
            wallImage(tex);
            I_BusyTick();
            ++images;
            ++parts[0].images;
        }
    endPart(parts[0]);
    for (int flat = 0; flat < static_cast<int>(flats.size()) && room(); ++flat)
        if (flats[flat] && flat != R_Data().skyflatnum) {
            flatImageOf(flat);
            I_BusyTick();
            ++images;
            ++parts[1].images;
        }
    endPart(parts[1]);
    std::vector<char> sprites(static_cast<std::size_t>(numsprites));
    for (const mobj_t* mo : P_Mobjs())
        sprites[mo->sprite] = 1;
    for (std::size_t i = 0; i < sprites.size() && room(); ++i) {
        if (!sprites[i])
            continue;
        const spritedef_t& def = R_Data().sprites[i];
        for (int f = 0; f < def.numframes; ++f)
            for (int r = 0; r < (def.spriteframes[f].rotate < 0 ? 0
                                 : def.spriteframes[f].rotate   ? 8
                                                                : 1);
                 ++r) {
                spriteImage(def.spriteframes[f].lump[r]);
                I_BusyTick();
                ++images;
                ++parts[2].images;
            }
    }
    endPart(parts[2]);
    unlockImages();
    // (The geometry lives outside the zone: on the PSP, in the heap left.)
    auto bytes = [](const auto& v) { return v.capacity() * sizeof(v[0]); };
    const std::size_t geometry =
        bytes(g_points) + bytes(g_pieceCorners) + bytes(g_subsectorGeometry) + bytes(g_segPoints) +
        bytes(g_segPointBase) + bytes(g_segPointOffset) + bytes(g_nodeBoxes);
    const std::uint64_t end = clock.microseconds();
    const std::size_t imageBytes = madeImageBytes();
    I_Printf("hw: level prepared in %d ms (%d images of %zu KiB, %zu KiB of geometry): polygons "
             "%d ms, edges %d ms, boxes %d ms, images %d ms\n",
             static_cast<int>((end - start) / 1000), images, imageBytes / 1024, geometry / 1024,
             g_prepareTimes.polygons, g_prepareTimes.edges, g_prepareTimes.boxes,
             static_cast<int>((end - imagesStart) / 1000));
    static const char* const kParts[] = {"walls", "flats", "sprites"};
    std::string line;
    for (int i = 0; i < 3; ++i) {
        char text[96];
        std::snprintf(text, sizeof text, "%s%d %s %u ms (%u reads, %u KiB)", i ? ", " : "",
                      parts[i].images, kParts[i], static_cast<unsigned>(parts[i].micros / 1000),
                      static_cast<unsigned>(parts[i].reads),
                      static_cast<unsigned>(parts[i].bytes / 1024));
        line += text;
    }
    I_Printf("hw: images: %s\n", line.c_str());
    // -imagehash: every image prepared, as the graphics chip takes it (a
    // change to how they are made checked to make the same).
    if (M_CheckParm("-imagehash"))
        I_Printf("hw: image digest %08x\n", static_cast<unsigned>(madeImageDigest()));
}

bool R_HardwareChosen()
{
    return M_Settings().video_hardware && platform::renderer3d() != nullptr;
}

bool R_HardwareTooBig()
{
    return R_HardwareChosen() && g_geometryTooBig && G_Session().gamestate == GS_LEVEL;
}

bool R_HardwareReady()
{
    if (takeSceneMemory())
        return true;
    drawInSoftware();
    return false;
}

bool R_HardwareDraws()
{
    // -hardware keeps hardware rendering on in a logging run (tests of the
    // hardware path compare only the game-logic hashes).
    const bool forced = M_CheckParm("-hardware") != 0;
    return R_HardwareChosen() && !g_geometryTooBig && (forced || !SL_NeedsSoftwareFrames());
}

void HardwareRenderer::prepareWipe(player_t* player)
{
    if (!g_frameHasScene)
        return;
    g_frameHasScene = false;
    prepareHud(false);
    if (g_geometryValid && g_sceneLevel == g_levelLoads) {
        // Same level: draw the view the scene showed, in software.
        R_RenderPlayerView(player);
        return;
    }
    for (int y = 0; y < R_View().frameheight; ++y)
        std::memset(screens[0] + (R_View().framey + y) * SCREENPITCH + R_View().framex, g_black,
                    R_View().framewidth);
}

void HardwareRenderer::beginFrame(bool draws)
{
    if (!draws)
        g_frameHasScene = false;
    if (!R_HardwareChosen())
        giveSceneMemory(); // (SOFTWARE chosen: the zone's again)
    g_shadeOpacity = -1;   // (this frame's own, if any, as it is drawn)
    // The previous scene has been presented: its images may be purged.
    unlockImages();
    // (The 2D off the key: over the scene, or over a view layer.)
    prepareHud(draws || VIEWSCALE > 1);
}

void HardwareRenderer::drawView(player_t* player)
{
    drawScene(player);
    const platform::PhaseScope phase(platform::Phase::Weapon);

    // The view window of the indexed frame shows the scene; the weapon is
    // drawn over it in software.
    for (int y = 0; y < R_View().frameheight; ++y)
        std::memset(screens[0] + (R_View().framey + y) * SCREENPITCH + R_View().framex, g_key,
                    R_View().framewidth);
    if (!R_View().viewangleoffset) {
        // Partial invisibility: the weapon darkens the scene behind it (the
        // software fuzz would read the frame, which holds no scene here).
        void (*fuzz)() = fuzzcolfunc;
        fuzzcolfunc = [] {
            g_shadeDrawn = true;
            R_DrawShadeColumn(static_cast<byte>(g_shade));
        };
        g_shadeDrawn = false;
        R_DrawPlayerSprites();
        fuzzcolfunc = fuzz;
        if (g_shadeDrawn)
            useShade(kSpectreOpacity);
    }
    g_frameHasScene = true;
}

void HardwareRenderer::redrawUnderWipe(player_t* player)
{
    const int shade = g_shadeOpacity; // (the frame melting in: its shade again)
    beginFrame(true);
    drawScene(player);
    g_frameHasScene = true;
    if (shade >= 0)
        useShade(shade);
}

void R_HardwareDimScene(byte* dim, int opacity)
{
    if (!g_frameHasScene)
        return;
    dim[g_key] = dim[g_shade] = static_cast<byte>(g_shade);
    useShade(opacity);
}

int R_HardwareKey()
{
    return g_key;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_sceneBlock, g_sceneLevel, g_levelLoads, g_shadeDrawn, g_frameHasScene, g_geometryOnly,
         g_shadeOpacity);

} // namespace engine
