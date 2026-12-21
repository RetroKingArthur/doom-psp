// SPDX-License-Identifier: GPL-2.0-or-later
//
// Keeps the 3D scene's textures in the spare VRAM (GuContext::spareVram).
//
// The engine's textures live in main memory, and the GE reading them there
// shares the bus with the CPU walking the map, which is what limits the
// frame rate. A texture the scene binds is copied into VRAM once, by the GE
// itself (a block transfer in the list being recorded: no CPU time), and
// drawn from there while it stays: in a level, most frames copy nothing.
//
// Space is handed out round the area in order; what was there before goes
// (never a texture this scene has drawn with: one that does not fit then
// is drawn from main memory). All of it is the GE's, in the order the lists
// run, so a texture copied over another is copied after the draws that used
// that one.
//
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace psp {

class TextureCache
{
public:
    static TextureCache& instance();

    // A scene starts. `use`: keep textures in VRAM (else every one is drawn
    // from main memory and the cache is emptied).
    void beginScene(bool use);

    struct Place
    {
        const void* address; // for the GE: in VRAM, or the pixels themselves
        bool copied;         // a copy was just recorded (rebind the texture)
    };
    // Where the GE takes a texture from, copying it into VRAM in the list
    // being recorded if it is not there yet. `rows`: as written (whole
    // blocks of 8).
    Place place(const std::uint8_t* pixels, int width, int rows);

    // The texture at `pixels` was written again (or is new there).
    void forget(const std::uint8_t* pixels);

    // The melt's kept frame takes the start of the area (a melt shows it),
    // or gives it back. Applied at the next scene: the textures that were
    // there evicted then, even if the melt is over by that scene (the
    // frame was copied over them all the same).
    void setKeptFrame(bool kept)
    {
        if (kept)
            keptOverwrote_ = true;
        keptFrame_ = kept;
    }

    struct Stats
    {
        int hits = 0;   // textures bound from VRAM
        int copies = 0; // copied into it
        int misses = 0; // bound from main memory (no room, or off)
        std::uint32_t copiedBytes = 0;
        std::uint32_t heldBytes = 0; // in VRAM now
    };
    Stats takeStats();

private:
    TextureCache();

    static constexpr int kPageBytes = 512;
    static constexpr int kMaxPages = 0xac000 / kPageBytes;
    static constexpr int kHashSize = 4096; // > 2 * kMaxPages, a power of two
    static constexpr std::int16_t kNone = -1;

    struct Entry
    {
        const std::uint8_t* pixels = nullptr;
        std::uint16_t first = 0; // page
        std::uint16_t pages = 0;
        std::uint32_t scene = 0; // last drawn with
    };

    void clear();
    int allocate(int pages);
    void evict(int entry);
    int find(const std::uint8_t* pixels) const;
    static unsigned slotOf(const std::uint8_t* pixels);

    int pages_ = 0;     // in the area
    int keptPages_ = 0; // the kept frame's part
    int low_ = 0;       // the first page in use (past the kept frame while it shows)
    int head_ = 0;      // where the next texture goes
    std::atomic<bool> keptFrame_{false}; // (set where frames are presented)
    // The kept frame copied over the area's start since the last scene.
    std::atomic<bool> keptOverwrote_{false};
    bool full_ = false; // nothing more fits this scene
    std::uint32_t scene_ = 0;
    unsigned generation_ = ~0u;
    char* vram_ = nullptr; // the area, as the GE addresses it

    std::array<Entry, kMaxPages> entries_{};
    std::array<std::int16_t, kMaxPages> freeEntries_{};
    int freeCount_ = 0;
    std::array<std::int16_t, kMaxPages> owner_{}; // entry per page
    std::array<std::int16_t, kHashSize> hash_{};  // entries by pixels
    Stats stats_;
};

} // namespace psp
