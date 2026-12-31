// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspVideo.h"

#include "PspShots.h"

#include "GuContext.h"
#include "PspTextureCache.h"
#include "SceIo.h"

#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <psputils.h>

#include <algorithm>
#include <iterator>

namespace psp {

namespace {

// 2D vertex with 16-bit texel coordinates (GU_TRANSFORM_2D: u/v are texels).
struct SpriteVertex
{
    std::uint16_t u, v;
    std::int16_t x, y, z;
};

constexpr int kVertexFormat = GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D;

// The GE texture cache works best with narrow slices; wide sprites thrash
// it. 32 texels per slice keeps a slice inside the 8 KiB cache.
constexpr int kSliceWidth = 32;

int nextPowerOfTwo(int v)
{
    int p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

} // namespace

void PspVideo::configure(const platform::VideoOptions& options)
{
    options_ = options;
    if (srcWidth_ > 0)
        computeLayout();
}

bool PspVideo::init(int width, int height, int pitch)
{
    if (!resize(width, height, pitch))
        return false;
    GuContext::instance().init();
    return true;
}

bool PspVideo::resize(int width, int height, int pitch)
{
    // T8 textures need a buffer width that is a multiple of 16 texels.
    if (pitch % 16 != 0 || pitch < width)
        return false;

    srcWidth_ = width;
    srcPitch_ = pitch;
    srcHeight_ = height;
    texWidth_ = nextPowerOfTwo(pitch);
    texHeight_ = nextPowerOfTwo(height);
    computeLayout();
    return true;
}

void PspVideo::computeLayout()
{
    constexpr int sw = GuContext::kScreenWidth;
    constexpr int sh = GuContext::kScreenHeight;

    if (options_.keepAspect) {
        // Doom's 320x200 is displayed at 4:3 (non-square pixels).
        dstH_ = sh;
        dstW_ = (sh * 4 + 1) / 3;
        if (dstW_ > sw) {
            dstW_ = sw;
            dstH_ = (sw * 3) / 4;
        }
    } else {
        dstW_ = sw;
        dstH_ = sh;
    }
    dstX_ = (sw - dstW_) / 2;
    dstY_ = (sh - dstH_) / 2;
}

void PspVideo::showPart(int x, int y, int width, int height)
{
    const bool whole = width <= 0 || height <= 0;
    partX_ = whole ? 0 : x;
    partY_ = whole ? 0 : y;
    partW_ = whole ? 0 : width;
    partH_ = whole ? 0 : height;
}

void PspVideo::shutdown()
{
    GuContext::instance().shutdown();
}

void PspVideo::setPalette(const platform::Rgb* colors)
{
    for (int i = 0; i < 256; ++i) {
        clut_[i] = 0xff000000u | (static_cast<std::uint32_t>(colors[i].b) << 16) |
                   (static_cast<std::uint32_t>(colors[i].g) << 8) |
                   static_cast<std::uint32_t>(colors[i].r);
    }
    paletteDirty_ = true;
}

namespace {

// One frame at a time on the GE: the game's thread and the loading wheel's
// (System::startAnimation) both present.
class PresentLock
{
public:
    PresentLock() { sceKernelWaitSema(sema(), 1, nullptr); }
    ~PresentLock() { sceKernelSignalSema(sema(), 1); }
    PresentLock(const PresentLock&) = delete;
    PresentLock& operator=(const PresentLock&) = delete;

private:
    static SceUID sema()
    {
        // (Made by the first frame, the game's thread's, before any other.)
        static const SceUID id = sceKernelCreateSema("doom_present", 0, 1, 1, nullptr);
        return id;
    }
};

} // namespace

namespace {

// A place in VRAM as the GE takes it (an address, not an offset).
void* vramAddress(void* offset)
{
    return static_cast<char*>(sceGeEdramGetAddr()) + reinterpret_cast<std::uintptr_t>(offset);
}

} // namespace

void PspVideo::present(const std::uint8_t* pixels)
{
    presentFrame(pixels, nullptr, 0, 0);
}

void PspVideo::presentMelting(const std::uint8_t* pixels, const int* drops, int columns, int height)
{
    presentFrame(pixels, drops, columns, height);
}

bool PspVideo::keepShownFrame()
{
    const PresentLock lock;
    auto& gu = GuContext::instance();
    // (A scene waiting for its frame: what is shown is about to change.)
    if (!gu.initialized() || gu.scenePending())
        return false;
    // The GE copies it, block by block: no CPU time, no RAM.
    gu.beginFrame(false);
    sceGuCopyImage(GU_PSM_8888, 0, 0, GuContext::kScreenWidth, GuContext::kScreenHeight,
                   GuContext::kBufferWidth, vramAddress(gu.shownBuffer()), 0, 0,
                   GuContext::kBufferWidth, vramAddress(GuContext::keptBuffer()));
    sceGuTexSync();
    gu.endFrame();
    // Textures kept there are gone; none goes there while the melt runs.
    TextureCache::instance().setKeptFrame(true);
    return true;
}

void PspVideo::drawMelt(const int* drops, int columns, int height)
{
    constexpr int kWidth = GuContext::kScreenWidth, kHeight = GuContext::kScreenHeight;
    sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
    sceGuTexImage(0, 512, 512, GuContext::kBufferWidth, vramAddress(GuContext::keptBuffer()));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    auto* verts = static_cast<SpriteVertex*>(sceGuGetMemory(columns * 2 * sizeof(SpriteVertex)));
    int count = 0;
    for (int i = 0; i < columns; ++i) {
        const int drop = std::clamp(drops[i], 0, height) * kHeight / height;
        if (drop >= kHeight)
            continue;
        const int x0 = i * kWidth / columns, x1 = (i + 1) * kWidth / columns;
        verts[count * 2] = {static_cast<std::uint16_t>(x0), 0, static_cast<std::int16_t>(x0),
                            static_cast<std::int16_t>(drop), 0};
        verts[count * 2 + 1] = {static_cast<std::uint16_t>(x1),
                                static_cast<std::uint16_t>(kHeight - drop),
                                static_cast<std::int16_t>(x1), kHeight, 0};
        ++count;
    }
    if (count == 0)
        return;
    sceKernelDcacheWritebackRange(verts, static_cast<unsigned>(count * 2 * sizeof(SpriteVertex)));
    sceGuDrawArray(GU_SPRITES, kVertexFormat, count * 2, nullptr, verts);
}

void PspVideo::presentFrame(const std::uint8_t* pixels, const int* drops, int columns, int height)
{
    const PresentLock lock;
    auto& gu = GuContext::instance();
    // Not melting (any more): the kept frame's VRAM can hold textures
    // again, from the next scene (this frame's lists finish here).
    if (!drops)
        TextureCache::instance().setKeptFrame(false);

    // The CPU wrote the frame through the data cache; the GE reads memory
    // directly, so push the dirty lines out first.
    sceKernelDcacheWritebackRange(pixels, static_cast<unsigned>(srcPitch_ * srcHeight_));
    if (paletteDirty_)
        sceKernelDcacheWritebackRange(clut_, sizeof(clut_));

    // Over a 3D scene (recorded by PspRenderer3D, which also clears the
    // screen) the frame is drawn with the transparent index letting the
    // scene through.
    // (A picture behind it: drawn first, its key as a scene's.)
    const Behind behind = behind_;
    behind_ = {};
    if (behind.pixels)
        overlayKey_ = behind.key;
    const bool overlay = (gu.scenePending() || behind.pixels) && overlayKey_ >= 0;
    // A shade in the frame: blended (only then: the GE's blending reads the
    // screen back).
    const bool shade = overlay && overlayShade_ >= 0 && overlayShade_ != overlayKey_;
    const std::uint32_t* clut = clut_;
    if (overlay) {
        std::copy(std::begin(clut_), std::end(clut_), std::begin(keyedClut_));
        keyedClut_[overlayKey_] &= 0x00ffffffu;
        if (shade)
            keyedClut_[overlayShade_] = static_cast<std::uint32_t>(overlayShadeOpacity_) << 24;
        sceKernelDcacheWritebackRange(keyedClut_, sizeof(keyedClut_));
        clut = keyedClut_;
    }
    // What of the frame is shown, and where (showPart: a part of it, at the
    // screen's height at 4:3).
    const bool part = partW_ > 0 && partX_ + partW_ <= srcWidth_ && partY_ + partH_ <= srcHeight_;
    const int fromX = part ? partX_ : 0, fromY = part ? partY_ : 0;
    const int fromW = part ? partW_ : srcWidth_, fromH = part ? partH_ : srcHeight_;
    const int toH = part ? GuContext::kScreenHeight : dstH_;
    const int toW = part ? (GuContext::kScreenHeight * 4 + 1) / 3 : dstW_;
    const int toX = part ? (GuContext::kScreenWidth - toW) / 2 : dstX_;
    const int toY = part ? 0 : dstY_;
    // Only clear when there are borders to blank (a scene clears itself).
    const bool needsClear =
        !overlay && (toW != GuContext::kScreenWidth || toH != GuContext::kScreenHeight);
    // A frame with no scene under it (the software renderer's, the
    // launcher's, and so on) is copied into VRAM first and drawn from there:
    // a block transfer is the GE's quickest read of main memory, a texture
    // read from it, in its cache's small pieces, its slowest. (16 bytes
    // aligned, as the transfer wants; else as before.)
    // (A row more than the frame: smoothing blends its last row with the
    // next in memory, as it did read from there.)
    const std::size_t frameBytes = static_cast<std::size_t>(srcPitch_) * (srcHeight_ + 1);
    const bool viaVram = !overlay && !behind.pixels &&
                         (reinterpret_cast<std::uintptr_t>(pixels) & 15) == 0 &&
                         srcPitch_ % 2 == 0 && frameBytes <= GuContext::kFrameCopyBytes;
    // (What the CPU waits for the GE: the frame before shown, the copy.)
    const std::uint64_t waitStart = sceKernelGetSystemTimeWide();
    gu.waitPresented();
    void* const copy = viaVram ? vramAddress(GuContext::frameCopyBuffer()) : nullptr;
    if (viaVram) {
        // A list of its own, waited for: then the CPU may write the frame
        // again, the rest drawn from the copy. (Its bytes as 16-bit pixels:
        // half as many, the same bytes.)
        gu.beginFrame(false);
        sceGuCopyImage(GU_PSM_4444, 0, 0, srcPitch_ / 2, srcHeight_ + 1, srcPitch_ / 2,
                       const_cast<std::uint8_t*>(pixels), 0, 0, srcPitch_ / 2, copy);
        sceGuTexSync();
        gu.endFrame();
    }
    std::uint64_t waited = sceKernelGetSystemTimeWide() - waitStart;
    gu.beginFrame(needsClear);
    // A screenshot: the frame shown now (the one before this), copied by the
    // GE into memory first.
    std::uint32_t* const shot = shots::target();
    if (shot)
        sceGuCopyImage(GU_PSM_8888, 0, 0, shots::kWidth, shots::kHeight, GuContext::kBufferWidth,
                       vramAddress(gu.shownBuffer()), 0, 0, shots::kStride, shot);
    overlayKey_ = -1;
    overlayShade_ = -1;
    if (behind.pixels) {
        sceKernelDcacheWritebackRange(behind.pixels,
                                      static_cast<unsigned>(behind.stride * behind.height * 4));
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
        sceGuTexImage(0, 512, 512, behind.stride, behind.pixels);
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
        sceGuTexFilter(GU_LINEAR, GU_LINEAR);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        sceGuTexFlush();
        const int slices = (behind.width + kSliceWidth - 1) / kSliceWidth;
        auto* verts = static_cast<SpriteVertex*>(sceGuGetMemory(slices * 2 * sizeof(SpriteVertex)));
        for (int i = 0; i < slices; ++i) {
            const int u0 = i * kSliceWidth, u1 = std::min(u0 + kSliceWidth, behind.width);
            verts[i * 2] = {static_cast<std::uint16_t>(u0), 0,
                            static_cast<std::int16_t>(u0 * GuContext::kScreenWidth / behind.width),
                            0, 0};
            verts[i * 2 + 1] = {
                static_cast<std::uint16_t>(u1), static_cast<std::uint16_t>(behind.height),
                static_cast<std::int16_t>(u1 * GuContext::kScreenWidth / behind.width),
                static_cast<std::int16_t>(GuContext::kScreenHeight), 0};
        }
        sceKernelDcacheWritebackRange(verts,
                                      static_cast<unsigned>(slices * 2 * sizeof(SpriteVertex)));
        sceGuDrawArray(GU_SPRITES, kVertexFormat, slices * 2, nullptr, verts);
    }

    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, clut); // loads in blocks of 8 entries
    paletteDirty_ = false;

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_T8, 0, 0, GU_FALSE);
    sceGuTexImage(0, texWidth_, texHeight_, srcPitch_, viaVram ? copy : pixels);
    if (overlay) {
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
        sceGuAlphaFunc(GU_GREATER, 0, 0xff);
        sceGuEnable(GU_ALPHA_TEST);
        if (shade) {
            sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
            sceGuEnable(GU_BLEND);
        }
    } else
        sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    const int filter = options_.smooth ? GU_LINEAR : GU_NEAREST;
    sceGuTexFilter(filter, filter);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();

    // Draw the image as vertical slices, each a 2-vertex GU_SPRITES quad.
    const int slices = (fromW + kSliceWidth - 1) / kSliceWidth;
    auto* verts = static_cast<SpriteVertex*>(sceGuGetMemory(slices * 2 * sizeof(SpriteVertex)));
    for (int i = 0; i < slices; ++i) {
        const int u0 = i * kSliceWidth;
        const int u1 = std::min(u0 + kSliceWidth, fromW);
        const int x0 = toX + (u0 * toW) / fromW;
        const int x1 = toX + (u1 * toW) / fromW;

        SpriteVertex& a = verts[i * 2];
        SpriteVertex& b = verts[i * 2 + 1];
        a = {static_cast<std::uint16_t>(fromX + u0), static_cast<std::uint16_t>(fromY),
             static_cast<std::int16_t>(x0), static_cast<std::int16_t>(toY), 0};
        b = {static_cast<std::uint16_t>(fromX + u1), static_cast<std::uint16_t>(fromY + fromH),
             static_cast<std::int16_t>(x1), static_cast<std::int16_t>(toY + toH), 0};
    }
    sceKernelDcacheWritebackRange(verts, static_cast<unsigned>(slices * 2 * sizeof(SpriteVertex)));
    sceGuDrawArray(GU_SPRITES, kVertexFormat, slices * 2, nullptr, verts);
    if (drops && columns > 0 && height > 0)
        drawMelt(drops, columns, height);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);

    // Drawn from the copy alone (no screenshot to take from it): the flip
    // thread waits for the GE and shows it, and the game goes on to the
    // next frame. Else the GE runs the list while we wait here. Shown at
    // the next display refresh with vsync if the frame before came within a
    // refresh, else at once (GuContext::present).
    if (viaVram && !shot) {
        gu.endFrameAndPresentLater(options_.vsync);
        presentStats_ = {static_cast<std::uint32_t>(waited)};
        return;
    }
    const std::uint64_t t0 = sceKernelGetSystemTimeWide();
    gu.endFrame();
    waited += sceKernelGetSystemTimeWide() - t0;
    presentStats_ = {static_cast<std::uint32_t>(waited)};
    if (shot)
        shots::captured();
    shots::giveTime(); // (a shot being saved: its share of the time)
    gu.present(options_.vsync);
}

bool PspVideo::takeScreenshot()
{
    return shots::request();
}

std::string PspVideo::screenshotNews()
{
    return shots::news();
}

bool PspVideo::screenshotButton() const
{
    return shots::watched();
}

bool PspVideo::screenshotWanted() const
{
    return shots::wanted();
}

std::string PspVideo::screenshotFolder() const
{
    return shots::folder();
}

void PspVideo::setScreenshotTag(const std::string& tag)
{
    shots::setTag(tag);
}

bool PspVideo::drawBehind(const std::uint32_t* pixels, int width, int height, int stride, int key)
{
    if (!pixels || width <= 0 || height <= 0 || width > 512 || height > 512 || stride < width ||
        key < 0 || key > 255)
        return false;
    behind_ = {pixels, width, height, stride, key};
    return true;
}

void PspVideo::captureDisplay()
{
    // PPSSPP's test device: writes the display to the screenshot comparison
    // (PPSSPPHeadless --screenshot). The device does not exist on hardware.
    constexpr unsigned int kEmitScreenshot = 0x20;
    sceio::devctl("kemulator:", kEmitScreenshot);
}

} // namespace psp
