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
//    its corners white, the level not cut up to light them), times the
//    vertex colour and the texel; DRAW DISTANCE's fog by the view depth.
//  * Kept vertices (keepVertices): the level's walls and floors written
//    once into a pool of GPU memory and drawn from there (32-bit indices
//    into it), not copied each frame.
//  * Sky marks and fog passes in the stencil, as the PSP's.
//
#pragma once

#include "../Platform.h"

#include <psp2/gxm.h>

#include <array>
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
    bool keepsVertices() const override { return keptReady_; }
    platform::Vertex3D* keepVertices(int count) override;
    void releaseKept(platform::Vertex3D* kept, int count) override;
    void releaseAllKept() override;
    void drawKept(const platform::Texture3D& texture, platform::Blend3D blend,
                  const platform::Vertex3D* kept, int count) override;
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
    };

    // Kept vertices, in one block of GPU memory, in units of four: a piece
    // let go is used again for one as long once the GPU is done with it;
    // all let go at once (a level's end), the pool starts over then.
    class KeptPool
    {
    public:
        bool init();
        platform::Vertex3D* take(int count);
        void release(const platform::Vertex3D* kept, int count, unsigned frame);
        void releaseAll(unsigned frame);
        // At a frame's start (see TexturePool::collect).
        void collect(unsigned frame);
        const platform::Vertex3D* base() const { return base_; }

    private:
        static constexpr int kUnit = 4; // vertices
        platform::Vertex3D* base_ = nullptr;
        std::uint32_t units_ = 0, used_ = 0; // in all; taken from the start
        // Pieces free again, by their length: their first units.
        std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> free_;
        struct Retired
        {
            std::uint32_t at, units;
            unsigned frame;
        };
        std::vector<Retired> retired_;
        bool restarting_ = false; // (all let go: none taken until the GPU is done)
        unsigned restartFrame_ = 0;
        unsigned frame_ = 0;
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
        bool kept;           // its vertices kept (first: in the kept pool), else the window's
        std::uint16_t count; // its vertices, from first
        std::uint32_t first;
        float light; // its light (setLight; below 0: none)
    };

    bool makePrograms();
    const std::uint32_t* paletteFor(const std::uint8_t* remap);
    const std::uint32_t* whitePalette();
    platform::Vertex3D* record(const TexturePool::Entry* texture, platform::Blend3D blend,
                               int count);
    // The texture's copy for a polygon drawn with it (ok false: not drawn).
    const TexturePool::Entry* textureFor(const platform::Texture3D& texture,
                                         platform::Blend3D blend, bool& ok);
    // A polygon into the window: its palette and the state set now.
    bool addDraw(const TexturePool::Entry* texture, platform::Blend3D blend, bool kept,
                 std::uint32_t first, int count);
    void flushWindow();
    void bindDraw(const Draw& draw);
    void use3D();

    VitaVideo& video_;
    TexturePool pool_;
    bool poolReady_ = false;
    KeptPool kept_;
    bool keptReady_ = false;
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

    // The window: polygons recorded, their vertices in the ring from
    // windowVertices_ (kWindowVertices at most).
    static constexpr int kWindowDraws = 256;
    static constexpr int kWindowVertices = 8192;
    std::array<Draw, kWindowDraws> window_{};
    int windowCount_ = 0;
    platform::Vertex3D* windowVertices_ = nullptr;
    int windowUsed_ = 0;
    int windowRoom_ = 0; // vertices the block has from windowVertices_ on

    // Bound since the last draw of another kind (nullptr: none).
    const void* boundProgram_ = nullptr;
    const void* boundVertex_ = nullptr;

    // The programs: one vertex program, a fragment program per blend.
    SceGxmVertexProgram* vertex_ = nullptr;
    SceGxmVertexProgram* keptVertex_ = nullptr; // (32-bit indices)
    const SceGxmProgram* vertexGxp_ = nullptr;
    const SceGxmProgramParameter* uniformRows_[4] = {};
    const SceGxmProgramParameter* uniformFog_ = nullptr;
    const SceGxmProgramParameter* uniformLight_ = nullptr;
    SceGxmFragmentProgram* opaque_ = nullptr;
    SceGxmFragmentProgram* masked_ = nullptr;
    SceGxmFragmentProgram* translucent_ = nullptr;
    SceGxmFragmentProgram* fogPass_ = nullptr;
    SceGxmFragmentProgram* depthOnly_ = nullptr;
};

} // namespace vita
