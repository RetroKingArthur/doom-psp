// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hardware 3D rendering with the PSP Graphics Engine.
//
// Textures are 8-bit indexed (GU_PSM_T8) and expanded by the GE's colour
// look-up table, so palette effects cost nothing extra and remaps (player
// colours) are just another CLUT. Lighting is a per-vertex colour
// modulating the texel. Polygons are clipped against the view frustum on the
// CPU first: the GE discards triangles that cross the near plane or reach
// far outside the screen instead of clipping them.
//
// Polygons are collected in windows of up to 128 and sent grouped by state
// (texture, CLUT, blend), their vertices staying in one arena the GE reads.
// The commands go into chunks sent to the GE as they fill (no system call
// per draw; the GE draws while the CPU records), and the frame PspVideo
// presents next draws the indexed HUD frame over it.
//
#pragma once

#include "../Platform.h"

#include <array>
#include <cstdint>

namespace psp {

class PspVideo;

class PspRenderer3D final : public platform::Renderer3D
{
public:
    explicit PspRenderer3D(PspVideo& video) : video_(video) {}

    void beginScene(const platform::Camera3D& camera, int transparentIndex) override;
    void setRemap(const std::uint8_t* remap) override;
    void setSkyMark(int mark) override { skyMark_ = static_cast<std::uint8_t>(mark & 15); }
    void drawBackground(const platform::Texture3D& texture, const platform::BackgroundStop* stops,
                        int count, float v0, float v1, bool masked, int mark) override;
    void drawPolygon(const platform::Texture3D& texture, platform::Blend3D blend,
                     const platform::Vertex3D* vertices, int count) override;
    void setBounds(const platform::Bounds3D* bounds) override;
    void endScene() override;
    void setShadeIndex(int index, int opacity) override;
    void textureWritten(const platform::Texture3D& texture, bool inBlocks) override;
    bool textureBlocks() const override { return true; }
    bool fogsByDistance() const override { return true; }
    Stats takeStats() override;
    std::size_t sceneMemoryBytes() override;
    void setSceneMemory(void* memory) override;
    // Whether the game's zone was made with memory to spare: then the scene
    // memory is the renderer's own, from the heap, for good (asked at the
    // first scene; else it is the game's, from its zone).
    void setRoomyCheck(bool (*roomy)()) { roomy_ = roomy; }

private:
    bool (*roomy_)() = nullptr;

    struct Plane
    {
        float x, y, z, d; // inside when x*px + y*py + z*pz + d >= 0
    };

    const std::uint32_t* clutFor(const std::uint8_t* remap);
    // White, the transparent index aside: a fog pass's texels take the
    // vertex colour and keep the texture's shape.
    const std::uint32_t* whiteClut();
    void bindTexture(const std::uint8_t* pixels, int width, int height, const std::uint32_t* clut);
    // Records a polygon for the current window and returns room for its
    // vertices (nullptr: no room left in the scene); flushWindow() sends
    // the window's polygons, grouped by state.
    platform::Vertex3D* record(const platform::Texture3D& texture, platform::Blend3D blend,
                               int count);
    void flushWindow();
    void bindBlend(platform::Blend3D blend);
    bool reserve(std::size_t bytes);

    PspVideo& video_;
    bool sceneOpen_ = false;
    Stats stats_;
    // Profiling (Camera3D::profile): the clock at the last lap, the clock's
    // own cost per reading, and the laps counted in each stage.
    bool profile_ = false;
    std::uint32_t lapStart_ = 0;
    float clockCost_ = 0;
    int testLaps_ = 0, clipLaps_ = 0, emitLaps_ = 0, sendLaps_ = 0;
    void lap(std::uint32_t& micros, int& laps);
    bool listFull_ = false;
    int key_ = 0;

    // View window on the screen.
    int viewX_ = 0, viewY_ = 0, viewW_ = 0, viewH_ = 0;
    std::array<Plane, 5> planes_{};
    // Each plane's normal's signs (this scene's): which end of a box along
    // each axis is the nearer to the plane's side (setBounds).
    std::array<std::uint8_t, 5> planeSigns_{};
    // From setBounds: the planes the polygons can cross (the rest they are
    // entirely inside), or all of them outside one plane.
    static constexpr unsigned kAllPlanes = (1u << 5) - 1;
    unsigned boundsPlanes_ = kAllPlanes;
    bool boundsOutside_ = false;

    // CLUTs built this scene, one per remap table (nullptr = none).
    struct Clut
    {
        const std::uint8_t* remap;
        const std::uint32_t* entries;
    };
    std::array<Clut, 16> cluts_{};
    int clutCount_ = 0;
    const std::uint32_t* whiteClut_ = nullptr; // this scene's (whiteClut)

    // Bound state, to skip redundant GE commands.
    const std::uint8_t* remap_ = nullptr;
    const std::uint32_t* boundClut_ = nullptr;
    const std::uint8_t* boundPixels_ = nullptr;
    const void* boundTexture_ = nullptr; // where the GE reads it (PspTextureCache)
    int boundBlend_ = -1;

    // Polygons recorded but not yet sent (see flushWindow); their vertices
    // are in the scene's vertex arena from windowFirst_ to arenaUsed_.
    static constexpr int kWindowDraws = 128;
    struct Draw
    {
        const std::uint8_t* pixels;
        int width, height;
        const std::uint32_t* clut;
        std::uint8_t blend;
        std::uint8_t mark; // a sky surface's (setSkyMark)
        int first, count;
    };
    // The stencil: a sky mark (0 to 15) or kFogStencil, as last set.
    static constexpr int kFogStencil = -1;
    void bindStencil(int state);
    int boundStencil_ = -2;
    std::uint8_t skyMark_ = 0;
    std::array<Draw, kWindowDraws> window_{};
    int windowCount_ = 0;
    int windowFirst_ = 0;
    int arenaUsed_ = 0;
};

} // namespace psp
