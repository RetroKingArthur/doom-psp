// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspTextureCache.h"

#include "GuContext.h"
#include "PspSystem.h"

#include <pspge.h>
#include <pspgu.h>

#include <algorithm>

namespace psp {

TextureCache& TextureCache::instance()
{
    static TextureCache cache;
    return cache;
}

TextureCache::TextureCache()
{
    pages_ = static_cast<int>(GuContext::spareVramBytes() / kPageBytes);
    keptPages_ = static_cast<int>(GuContext::keptBufferBytes() / kPageBytes);
    clear();
}

void TextureCache::clear()
{
    owner_.fill(kNone);
    hash_.fill(kNone);
    for (int i = 0; i < kMaxPages; ++i)
        freeEntries_[i] = static_cast<std::int16_t>(kMaxPages - 1 - i);
    freeCount_ = kMaxPages;
    stats_.heldBytes = 0;
    head_ = low_;
}

unsigned TextureCache::slotOf(const std::uint8_t* pixels)
{
    // Textures are 16-byte aligned.
    const auto bits = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(pixels) >> 4);
    return (bits * 2654435761u) >> 20; // 12 bits: kHashSize
}

int TextureCache::find(const std::uint8_t* pixels) const
{
    for (unsigned i = slotOf(pixels);; i = (i + 1) & (kHashSize - 1)) {
        const int e = hash_[i];
        if (e == kNone || entries_[e].pixels == pixels)
            return e;
    }
}

void TextureCache::evict(int entry)
{
    Entry& e = entries_[entry];
    for (int p = e.first; p < e.first + e.pages; ++p)
        owner_[p] = kNone;
    stats_.heldBytes -= static_cast<std::uint32_t>(e.pages) * kPageBytes;
    // Out of the table, moving back the entries after it that it had
    // pushed along (linear probing without markers).
    unsigned i = slotOf(e.pixels);
    while (hash_[i] != entry)
        i = (i + 1) & (kHashSize - 1);
    hash_[i] = kNone;
    for (unsigned j = (i + 1) & (kHashSize - 1); hash_[j] != kNone; j = (j + 1) & (kHashSize - 1)) {
        const unsigned home = slotOf(entries_[hash_[j]].pixels);
        // Stays if its home is after the hole, up to it (round the table).
        const bool stays = i <= j ? (i < home && home <= j) : (i < home || home <= j);
        if (stays)
            continue;
        hash_[i] = hash_[j];
        hash_[j] = kNone;
        i = j;
    }
    e.pixels = nullptr;
    freeEntries_[freeCount_++] = static_cast<std::int16_t>(entry);
}

// The first of `pages` pages taken for a texture (what held them evicted),
// or -1. Skips past textures this scene has drawn with; a whole round of
// those and nothing more is tried this scene.
int TextureCache::allocate(int pages)
{
    const int room = pages_ - low_;
    if (full_ || pages > room / 4 || freeCount_ == 0)
        return -1;
    for (int walked = 0; walked < room + pages;) {
        if (head_ < low_ || head_ + pages > pages_) {
            walked += std::max(0, pages_ - head_);
            head_ = low_;
            continue;
        }
        int busyEnd = -1; // past the last page drawn with this scene
        for (int p = head_; p < head_ + pages; ++p) {
            const int e = owner_[p];
            if (e != kNone && entries_[e].scene == scene_)
                busyEnd = entries_[e].first + entries_[e].pages;
        }
        if (busyEnd < 0) {
            for (int p = head_; p < head_ + pages; ++p)
                if (owner_[p] != kNone)
                    evict(owner_[p]);
            const int first = head_;
            head_ += pages;
            return first;
        }
        walked += busyEnd - head_;
        head_ = busyEnd;
    }
    full_ = true;
    return -1;
}

void TextureCache::beginScene(bool use)
{
    ++scene_;
    full_ = false;
    const unsigned generation =
        GuContext::instance().vramGeneration() + PspSystem::resumeGeneration();
    const int low = use ? (keptFrame_ ? keptPages_ : 0) : pages_;
    if (generation != generation_ || !vram_) {
        generation_ = generation;
        vram_ = static_cast<char*>(sceGeEdramGetAddr()) +
                reinterpret_cast<std::uintptr_t>(GuContext::spareVram());
        low_ = low;
        keptOverwrote_ = false; // (nothing kept to evict)
        clear();
        return;
    }
    // The kept frame (or nothing) is there now: what was cached there is
    // gone. Also when the melt is already over by this scene (a level
    // restarted after a death: the loading screen's frames end the melt
    // before the level's first scene): its frame was copied over them all
    // the same.
    int gone = low > low_ ? low : 0;
    if (keptOverwrote_.exchange(false))
        gone = std::max(gone, keptPages_);
    for (int p = 0; p < gone; ++p)
        if (owner_[p] != kNone)
            evict(owner_[p]);
    low_ = low;
}

TextureCache::Place TextureCache::place(const std::uint8_t* pixels, int width, int rows)
{
    if (low_ >= pages_) {
        ++stats_.misses;
        return {pixels, false};
    }
    int e = find(pixels);
    if (e != kNone) {
        entries_[e].scene = scene_;
        ++stats_.hits;
        return {vram_ + entries_[e].first * kPageBytes, false};
    }
    const unsigned bytes = static_cast<unsigned>(width) * static_cast<unsigned>(rows);
    const int pages = static_cast<int>((bytes + kPageBytes - 1) / kPageBytes);
    const int first = allocate(pages);
    if (first < 0) {
        ++stats_.misses;
        return {pixels, false};
    }
    e = freeEntries_[--freeCount_];
    entries_[e] = {pixels, static_cast<std::uint16_t>(first), static_cast<std::uint16_t>(pages),
                   scene_};
    for (int p = first; p < first + pages; ++p)
        owner_[p] = static_cast<std::int16_t>(e);
    unsigned i = slotOf(pixels);
    while (hash_[i] != kNone)
        i = (i + 1) & (kHashSize - 1);
    hash_[i] = static_cast<std::int16_t>(e);
    stats_.heldBytes += static_cast<std::uint32_t>(pages) * kPageBytes;

    // The GE copies it as 32-bit pixels, in rows of 512 bytes (a transfer
    // is at most 1024 wide and high), then what is left in one short row.
    // Images are 16-byte aligned, a whole number of 128-byte blocks.
    char* to = vram_ + first * kPageBytes;
    const unsigned rowsOf512 = bytes / 512, rest = bytes % 512;
    if (rowsOf512 > 0)
        sceGuCopyImage(GU_PSM_8888, 0, 0, 128, static_cast<int>(rowsOf512), 128,
                       const_cast<std::uint8_t*>(pixels), 0, 0, 128, to);
    if (rest > 0)
        sceGuCopyImage(GU_PSM_8888, 0, 0, static_cast<int>(rest / 4), 1, 128,
                       const_cast<std::uint8_t*>(pixels) + rowsOf512 * 512, 0, 0, 128,
                       to + rowsOf512 * 512);
    // Drawing waits for the copy.
    sceGuTexSync();
    ++stats_.copies;
    stats_.copiedBytes += bytes;
    return {to, true};
}

void TextureCache::forget(const std::uint8_t* pixels)
{
    if (!vram_)
        return;
    const int e = find(pixels);
    if (e != kNone)
        evict(e);
}

TextureCache::Stats TextureCache::takeStats()
{
    Stats stats = stats_;
    stats_ = {};
    stats_.heldBytes = stats.heldBytes;
    return stats;
}

} // namespace psp
