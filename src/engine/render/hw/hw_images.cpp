// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/m_memory.h"
#include "render/hw/hw_images.h"
#include "core/per_game.h"

#include "render/hw/hw_key.h"
#include "render/r_internal.h"
#include "render/r_local.h"
#include "core/z_zone.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace engine::hw {

namespace {

std::vector<CachedImage> g_walls;
std::vector<CachedImage> g_flats;
std::vector<CachedImage> g_sprites;
std::vector<CachedImage*> g_locked;
int g_scene = 0;
std::vector<CachedImage> g_skyForegrounds;

byte* allocateImage(CachedImage& image, int width, int height)
{
    const int rows = std::max(height, platform::kTextureMinRows);
    Z_NewArray<byte>(static_cast<std::size_t>(width) * rows + 15, PU_STATIC, &image.block);
    const auto address = reinterpret_cast<std::uintptr_t>(image.block);
    byte* pixels = image.block + ((16 - (address & 15)) & 15);
    image.texture = {pixels, width, height};
    image.lockedScene = g_scene;
    g_locked.push_back(&image);
    return pixels;
}

// True: images are written in the block layout the graphics hardware reads
// (platform::textureBlockOffset), saving the backend a pass rearranging them.
bool inBlocks()
{
    return platform::renderer3d()->textureBlocks();
}

// Where texel (x, y) of an image `width` wide is, in the layout written.
std::size_t texelAt(int x, int y, int width, bool blocks)
{
    return blocks ? platform::textureBlockOffset(x, y, width)
                  : static_cast<std::size_t>(y) * width + x;
}

// Fills the image with the transparent key: every row the backend may read.
void clearImage(byte* pixels, int width, int height)
{
    const int rows = std::max(height, platform::kTextureMinRows);
    std::memset(pixels, g_key, static_cast<std::size_t>(width) * rows);
}

void finishImage(CachedImage& image, int width, int height, bool blocks)
{
    image.width = width;
    image.height = height;
    platform::renderer3d()->textureWritten(image.texture, blocks);
}

// True when the image is built; locks it for this scene.
bool useImage(CachedImage& image)
{
    if (!image.block)
        return false;
    if (image.lockedScene != g_scene) {
        Z_ChangeTag(image.block, PU_STATIC);
        image.lockedScene = g_scene;
        g_locked.push_back(&image);
    }
    return true;
}


// Draws a patch column's posts into a column of `height` bytes.
void drawPosts(const post_t* post, byte* column, int height)
{
    for (; !post->isEnd(); post = post->next()) {
        const byte* src = post->pixels();
        const int top = post->topdelta;
        const int end = std::min<int>(top + post->length, height);
        for (int y = top; y < end; ++y)
            column[y] = g_keyRemap[src[y - top]];
    }
}

// Fills an image's first `width` columns, rows 0 to `height`, from columns
// drawn one at a time by fill(x, column) into a column of `height` bytes
// (the transparent key where it draws nothing). Doom's pictures are made of
// columns, the image is rows: written a column at a time, an image wider
// than a few dozen pixels has each pixel's write miss the PSP's data cache
// (some 60 cycles each, most of a level's images' time). So 16 columns are
// drawn into a strip, small enough to stay in the cache, then copied out a
// row of 16 at a time (in the block layout, a block's row: x0 is a multiple
// of 16).
template <typename Fill>
void fillColumns(byte* pixels, int stride, int width, int height, bool blocks, Fill&& fill)
{
    constexpr int kStrip = 16;
    static std::vector<byte> strip;
    PER_GAME(strip);
    strip.resize(static_cast<std::size_t>(kStrip) * height);
    for (int x0 = 0; x0 < width; x0 += kStrip) {
        const int n = std::min(kStrip, width - x0);
        for (int c = 0; c < n; ++c) {
            byte* column = &strip[static_cast<std::size_t>(c) * height];
            std::memset(column, g_key, static_cast<std::size_t>(height));
            fill(x0 + c, column);
        }
        for (int y = 0; y < height; ++y) {
            byte* row = pixels + texelAt(x0, y, stride, blocks);
            const byte* from = &strip[static_cast<std::size_t>(y)];
            for (int c = 0; c < n; ++c)
                row[c] = from[static_cast<std::size_t>(c) * height];
        }
    }
}

} // namespace

void unlockImages()
{
    for (CachedImage* image : g_locked)
        if (image->block)
            Z_ChangeTag(image->block, PU_CACHE);
    g_locked.clear();
}

void startSceneImages()
{
    ++g_scene;
}

void initImages()
{
    g_walls.assign(R_TextureCount(), {});
    g_skyForegrounds.assign(R_TextureCount(), {});
    g_flats.assign(R_FlatCount(), {});
    g_sprites.assign(R_SpriteLumpCount(), {});
}

void wallImageChanged(int tex)
{
    if (tex >= 0 && static_cast<std::size_t>(tex) < g_walls.size())
        g_walls[static_cast<std::size_t>(tex)].changed = true;
}

const CachedImage* wallImage(int tex)
{
    const MemScope owner(MemOwner::HwImages);
    CachedImage& image = g_walls[tex];
    const bool built = useImage(image);
    if (built && !image.changed)
        return &image;

    const int w = R_TextureWrapWidth(tex);
    const int h = std::max(1, R_TextureHeight(tex));
    const int tw = std::max(16, w);
    const int th = nextPowerOfTwo(h);
    // A changed texture (a fire sky) is converted into its image's own
    // block: the hardware may still be drawing the last frame from it.
    byte* pixels = built ? const_cast<byte*>(image.texture.pixels) : allocateImage(image, tw, th);
    image.changed = false;
    const bool blocks = inBlocks();
    clearImage(pixels, tw, th);
    fillColumns(pixels, tw, w, h, blocks, [tex, h](int x, byte* column) {
        if (const column_t* posts = R_GetColumnPosts(tex, x)) {
            drawPosts(posts, column, h);
        } else {
            const byte* src = R_GetColumn(tex, x);
            for (int y = 0; y < h; ++y)
                column[y] = g_keyRemap[src[y]];
        }
    });
    // Narrow textures repeat inside the minimum width.
    for (int x = w; x < tw; ++x)
        for (int y = 0; y < h; ++y)
            pixels[texelAt(x, y, tw, blocks)] = pixels[texelAt(x % w, y, tw, blocks)];
    finishImage(image, w, h, blocks);
    return &image;
}

// A sky foreground's image (ID24's SKYDEFS): its palette index 0 is
// see-through (the transparent key).
const CachedImage* skyForegroundImage(int tex)
{
    CachedImage& image = g_skyForegrounds[static_cast<std::size_t>(tex)];
    if (useImage(image))
        return &image;
    const int w = R_TextureWrapWidth(tex);
    const int h = std::max(1, R_TextureHeight(tex));
    const int tw = std::max(16, w);
    const int th = nextPowerOfTwo(h);
    byte* pixels = allocateImage(image, tw, th);
    const bool blocks = inBlocks();
    clearImage(pixels, tw, th);
    fillColumns(pixels, tw, tw, h, blocks, [tex, w, h](int x, byte* column) {
        const byte* src = R_GetColumn(tex, x % w);
        for (int y = 0; y < h; ++y)
            column[y] = src[y] == 0 ? g_key : g_keyRemap[src[y]];
    });
    finishImage(image, w, h, blocks);
    return &image;
}

const CachedImage* flatImageOf(int flat)
{
    const MemScope owner(MemOwner::HwImages);
    CachedImage& image = g_flats[flat];
    if (useImage(image))
        return &image;
    byte* pixels = allocateImage(image, 64, 64);
    const auto* src = W_CacheLumpNumAs<const byte>(firstflat + flat, PU_CACHE);
    const bool blocks = inBlocks();
    for (int y = 0; y < 64; ++y)
        for (int x0 = 0; x0 < 64; x0 += 16) {
            byte* row = pixels + texelAt(x0, y, 64, blocks);
            const byte* from = src + y * 64 + x0;
            for (int c = 0; c < 16; ++c)
                row[c] = g_keyRemap[from[c]];
        }
    finishImage(image, 64, 64, blocks);
    return &image;
}

const CachedImage* flatImage(int pic)
{
    return flatImageOf(R_Data().flattranslation[pic]);
}

const CachedImage* spriteImage(int lump)
{
    const MemScope owner(MemOwner::HwImages);
    CachedImage& image = g_sprites[lump];
    if (useImage(image))
        return &image;
    // Peek at the size first; the lump may be purged by the allocation.
    const auto* header = W_CacheLumpNumAs<const patch_t>(R_Data().firstspritelump + lump, PU_CACHE);
    const int w = std::max<int>(1, SHORT(header->width));
    const int h = std::max<int>(1, SHORT(header->height));
    const int tw = std::max(16, nextPowerOfTwo(w));
    const int th = nextPowerOfTwo(h);
    byte* pixels = allocateImage(image, tw, th);
    const bool blocks = inBlocks();
    clearImage(pixels, tw, th);
    const auto* patch = W_CacheLumpNumAs<const patch_t>(R_Data().firstspritelump + lump, PU_CACHE);
    fillColumns(pixels, tw, w, h, blocks,
                [patch, h](int x, byte* column) { drawPosts(patch->column(x), column, h); });
    finishImage(image, w, h, blocks);
    return &image;
}

std::size_t madeImageBytes()
{
    std::size_t imageBytes = 0;
    for (const std::vector<CachedImage>* kind : {&g_walls, &g_flats, &g_sprites})
        for (const CachedImage& image : *kind)
            if (image.block)
                imageBytes += static_cast<std::size_t>(image.texture.width) *
                              std::max(image.texture.height, platform::kTextureMinRows);
    return imageBytes;
}

std::uint32_t madeImageDigest()
{
    Fnv h;
    for (const std::vector<CachedImage>* kind : {&g_walls, &g_flats, &g_sprites})
        for (const CachedImage& image : *kind)
            if (image.block)
                h.add(image.texture.pixels,
                      static_cast<std::size_t>(image.texture.width) * image.texture.height);
    return static_cast<std::uint32_t>(h.value() ^ (h.value() >> 32));
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_skyForegrounds, g_flats, g_scene, g_walls, g_locked, g_sprites);

} // namespace engine::hw
