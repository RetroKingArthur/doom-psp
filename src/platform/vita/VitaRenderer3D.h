// SPDX-License-Identifier: GPL-2.0-or-later
//
// The engine's hardware 3D view on the Vita's GPU (GXM), at the screen's
// own resolution: the view window in frame pixels scaled as VitaVideo
// shows the frame (NATIVE's 480x272 frame: the scene at 960x544).
//
//  * Textures: 8-bit, copied into GPU memory when the engine writes them
//    (a pool kept for good, made once); a palette per colour remap each
//    scene (the GPU looks the colours up), the see-through index's alpha 0.
//  * Polygons: their vertices as the engine gives them (Vertex3D is the
//    GPU's vertex format) into this frame's part of the ring; collected in
//    windows and drawn grouped by blend, texture and palette, one indexed
//    triangle list a group. The GPU clips; the CPU only tests the boxes the
//    engine promises (setBounds) against the view.
//  * Light: Doom's diminishing light worked out at each pixel from its depth
//    (lightsByDistance: the engine gives each polygon's starting colormap,
//    carried in its vertices, not a batch's; its corners white, the level
//    not cut up to light them), times the
//    vertex colour and the texel; DRAW DISTANCE's fog by the view depth.
//  * Sky marks and fog passes in the stencil, as the PSP's.
//
#pragma once

#include "../Platform.h"

#include <psp2/gxm.h>
#include <psp2/kernel/threadmgr.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <vector>

namespace vita {

class VitaVideo;

class VitaRenderer3D final : public platform::Renderer3D
{
public:
    explicit VitaRenderer3D(VitaVideo& video) : video_(video) {}

    void beginScene(const platform::Camera3D& camera, int transparentIndex) override;
    void setRemap(const std::uint8_t* remap) override { remap_ = remap; }
    void setSkyMark(int mark) override { skyMark_ = static_cast<std::uint8_t>(mark & 15); }
    void drawBackground(const platform::Texture3D& texture, const platform::BackgroundStop* stops,
                        int count, float v0, float v1, bool masked, int mark) override;
    void drawPolygon(const platform::Texture3D& texture, platform::Blend3D blend,
                     const platform::Vertex3D* vertices, int count) override;
    void setBounds(const platform::Bounds3D* bounds) override;
    void endScene() override;
    void setShadeIndex(int index, int opacity) override;
    void textureWritten(const platform::Texture3D& texture, bool inBlocks) override;
    bool fogsByDistance() const override { return true; }
    bool lightsByDistance() const override { return true; }
    void setLight(float startmap) override { light_ = startmap; }
    Stats takeStats() override;

private:
    // GPU copies of the engine's textures, in one pool.
    class TexturePool
    {
    public:
        struct Entry
        {
            std::uint8_t* data = nullptr;
            std::size_t offset = 0, bytes = 0;
            int width = 0, height = 0;
            unsigned used = 0; // the frame it was last drawn in
        };
        bool init();
        // The copy of these pixels (nullptr: none, or no room).
        Entry* find(const std::uint8_t* pixels);
        // Copies them (anew: an older copy is let go once the GPU is done).
        Entry* write(const platform::Texture3D& texture);
        // At a frame's start: what was let go, and the GPU is done with,
        // is free again.
        void collect(unsigned frame);
        std::size_t heldBytes() const { return held_; }
        // Counts copies let go (an Entry* from before may be gone).
        unsigned changes() const { return changes_; }

    private:
        bool allocate(std::size_t bytes, std::size_t& offset);
        void release(std::size_t offset, std::size_t bytes);
        // Copies not drawn for the longest, let go until `bytes` fit.
        bool evict(std::size_t bytes);

        std::uint8_t* base_ = nullptr;
        std::size_t size_ = 0, held_ = 0;
        std::map<std::size_t, std::size_t> free_; // offset -> bytes, kept merged
        std::unordered_map<const std::uint8_t*, Entry> entries_;
        struct Retired
        {
            std::size_t offset, bytes;
            unsigned frame;
        };
        std::vector<Retired> retired_;
        unsigned frame_ = 0;
        unsigned changes_ = 0;
    };

    struct Plane
    {
        float x, y, z, d; // inside when x*px + y*py + z*pz + d >= 0
    };
    // One polygon waiting in the window.
    struct Draw
    {
        const TexturePool::Entry* texture;
        const std::uint32_t* palette;
        std::uint8_t blend;
        std::uint8_t mark;
        std::uint16_t first, count; // its vertices, from the window's first
    };
    // A vertex as the GPU reads it: the engine's, and its polygon's light
    // (setLight's starting colormap; none: far below any), so that the
    // light is no batch's (polygons in different light drawn together).
    struct GpuVertex
    {
        float u, v;
        std::uint32_t color;
        float x, y, z;
        float light;
    };

    bool makePrograms();
    const std::uint32_t* paletteFor(const std::uint8_t* remap);
    const std::uint32_t* findPalette(const std::uint8_t* remap);
    const std::uint32_t* whitePalette();
    GpuVertex* record(const TexturePool::Entry* texture, platform::Blend3D blend, int count);
    void flushWindow();
    // The render thread (core 1): the windows handed to it drawn in order
    // while the next is filled here (flushWindow). The GPU's context is the
    // thread's while a window is with it: used here only after drain().
    struct Window;
    void drawWindow(Window& w);
    void startRenderThread();
    static int renderEntry(SceSize args, void* argp);
    void waitFor(unsigned number); // until window `number` is drawn
    void drain();                  // the window handed on, every window drawn
    void bindDraw(const Draw& draw);
    void use3D();

    VitaVideo& video_;
    TexturePool pool_;
    bool poolReady_ = false;
    bool programsTried_ = false;
    bool sceneOpen_ = false;
    bool sceneFull_ = false;
    Stats stats_;
    int key_ = 0;
    const std::uint8_t* remap_ = nullptr;
    std::uint8_t skyMark_ = 0;
    float light_ = -1; // setLight's

    // The view window on the screen, and the camera's transform: rows of
    // the matrix from world to clip space (x, y, z, w), the fog's terms.
    int viewX_ = 0, viewY_ = 0, viewW_ = 0, viewH_ = 0;
    float rows_[4][4] = {};
    float fog_[4] = {};
    std::array<Plane, 5> planes_{};
    bool boundsOutside_ = false;

    // This scene's palettes (in the ring), one per remap.
    struct Palette
    {
        const std::uint8_t* remap;
        const std::uint32_t* entries;
    };
    std::array<Palette, 32> palettes_{};
    int paletteCount_ = 0;
    const std::uint32_t* white_ = nullptr;
    // The last polygon's texture copy and palette (most come in runs).
    const std::uint8_t* lastPixels_ = nullptr;
    TexturePool::Entry* lastEntry_ = nullptr;
    unsigned lastChanges_ = 0;
    const std::uint8_t* lastRemap_ = nullptr;
    const std::uint32_t* lastPalette_ = nullptr;

    // The window: polygons recorded, their vertices in the ring from
    // windowVertices_ (kWindowVertices at most).
    static constexpr int kWindowDraws = 1024;
    static constexpr int kWindowVertices = 8192;
    struct Window
    {
        std::array<Draw, kWindowDraws> draws{};
        int count = 0;
        GpuVertex* vertices = nullptr;
        std::uint16_t* indices = nullptr; // room for its triangles' (flushWindow's)
        unsigned number = 0;              // handed on as (0: never)
    };
    std::array<Window, 2> windows_{};
    int filling_ = 0;
    Draw* window_ = windows_[0].draws.data(); // the one filled
    int windowCount_ = 0;
    int windowTriangles_ = 0;
    SceUID renderThread_ = -1, readySema_ = -1, doneSema_ = -1;
    bool renderTried_ = false;
    unsigned handed_ = 0;           // windows handed on
    std::atomic<unsigned> done_{0}; // and drawn (the thread's)
    int batchesDrawn_ = 0;          // (the thread's; takeStats after endScene)
    GpuVertex* windowVertices_ = nullptr;
    int windowUsed_ = 0;
    int windowRoom_ = 0; // vertices the block has from windowVertices_ on

    // Bound since the last draw of another kind (nullptr: none).
    const void* boundProgram_ = nullptr;
    // The draw state set since (bindDraw; valid false: none known).
    struct Bound
    {
        bool valid = false;
        int depthWrite = -1;
        int stencil = -1; // a mark, 16: a fog pass's
        const TexturePool::Entry* texture = nullptr;
        const std::uint32_t* palette = nullptr;
    };
    Bound bound_;

    // The programs: one vertex program, a fragment program per blend.
    SceGxmVertexProgram* vertex_ = nullptr;
    const SceGxmProgram* vertexGxp_ = nullptr;
    const SceGxmProgramParameter* uniformRows_[4] = {};
    const SceGxmProgramParameter* uniformFog_ = nullptr;
    SceGxmFragmentProgram* opaque_ = nullptr;
    SceGxmFragmentProgram* masked_ = nullptr;
    SceGxmFragmentProgram* translucent_ = nullptr;
    SceGxmFragmentProgram* fogPass_ = nullptr;
    SceGxmFragmentProgram* depthOnly_ = nullptr;
};

} // namespace vita
