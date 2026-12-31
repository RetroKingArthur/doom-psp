// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaVideo.h"

#include "Gxm.h"

#include <psp2/kernel/processmgr.h>

#include <cstring>
#include <string>

namespace vita {

namespace {

constexpr int kBehindSize = 512; // drawBehind's pictures: at most 512 x 512

// A linear texture's rows: a multiple of 8 texels.
int textureStride(int width)
{
    return (width + 7) & ~7;
}

} // namespace

void VitaVideo::configure(const platform::VideoOptions& options)
{
    options_ = options;
    computeLayout();
}

bool VitaVideo::init(int width, int height, int pitch)
{
    Gxm& gxm = Gxm::instance();
    gxm.init();
    if (!gxm.started() || !gxm.ready())
        platform::system().fatalError(
            ("The Vita's GPU did not start: " +
             (gxm.error().empty() ? std::string("its programs") : gxm.error()))
                .c_str());
    return resize(width, height, pitch);
}

bool VitaVideo::resize(int width, int height, int pitch)
{
    if (width <= 0 || height <= 0 || pitch < width || width > Gxm::kWidth || height > Gxm::kHeight)
        return false;
    width_ = width;
    height_ = height;
    pitch_ = pitch;
    computeLayout();
    return true;
}

void VitaVideo::computeLayout()
{
    constexpr int sw = Gxm::kWidth;
    constexpr int sh = Gxm::kHeight;
    if (options_.keepAspect) {
        // Doom's 320x200 at 4:3 (its pixels taller than wide).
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

void VitaVideo::setPalette(const platform::Rgb* colors)
{
    for (int i = 0; i < 256; ++i)
        palette_[i] = 0xff000000u | (static_cast<std::uint32_t>(colors[i].b) << 16) |
                      (static_cast<std::uint32_t>(colors[i].g) << 8) | colors[i].r;
}

void VitaVideo::showPart(int x, int y, int width, int height)
{
    const bool whole = width <= 0 || height <= 0;
    partX_ = whole ? 0 : x;
    partY_ = whole ? 0 : y;
    partW_ = whole ? 0 : width;
    partH_ = whole ? 0 : height;
}

bool VitaVideo::drawBehind(const std::uint32_t* pixels, int width, int height, int stride, int key)
{
    if (!pixels || width <= 0 || height <= 0 || width > kBehindSize || height > kBehindSize ||
        key < 0 || key > 255)
        return false;
    // (Read at the next present, as the PSP's: the caller keeps it till then.)
    behind_ = pixels;
    behindWidth_ = width;
    behindHeight_ = height;
    behindStride_ = stride;
    behindKey_ = key;
    return true;
}

int VitaVideo::viewLayerScale(int frameWidth, int frameHeight) const
{
    // A frame that fits the screen a whole number of times over, as many
    // across as down (NATIVE's 480x272: twice).
    if (frameWidth <= 0 || frameHeight <= 0 || Gxm::kWidth % frameWidth != 0)
        return 1;
    const int scale = Gxm::kWidth / frameWidth;
    return frameHeight * scale == Gxm::kHeight ? scale : 1;
}

void VitaVideo::setViewLayer(const std::uint8_t* pixels, int pitch, int key)
{
    layer_ = pixels;
    layerPitch_ = pitch;
    layerKey_ = key;
}

void VitaVideo::setViewShade(int index, int opacity)
{
    shadeIndex_ = index;
    shadeOpacity_ = opacity;
}

void VitaVideo::present(const std::uint8_t* pixels)
{
    Gxm& gxm = Gxm::instance();
    if (!gxm.started() || width_ == 0)
        return;
    gxm.beginFrame(); // (begun already, under a 3D scene)
    gxm.use2D();
    stats_.gpuWaitMicros = gxm.lastWaitMicros();
    // The game running: the system not to suspend for want of a button
    // press (a demo, an intermission, a timedemo played to its end). Once
    // a second or so; the screen still dims and goes off as set.
    if (++framesSinceTick_ >= 30) {
        framesSinceTick_ = 0;
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
    }

    // This frame's copy of the frame and its palette, in the ring.
    const int stride = textureStride(width_);
    auto* const texels =
        static_cast<std::uint8_t*>(gxm.frameAlloc(static_cast<std::size_t>(stride) * height_, 16));
    auto* const palette = static_cast<std::uint32_t*>(gxm.frameAlloc(sizeof palette_, 64));
    const std::uint32_t* const behind = behind_;
    behind_ = nullptr;
    // A view layer (the frame's size times its scale): under the frame.
    const std::uint8_t* const layer = layer_;
    const int layerKey = layerKey_, shadeIndex = shadeIndex_, shadeOpacity = shadeOpacity_;
    layer_ = nullptr;
    shadeIndex_ = -1;
    // A 3D scene under the frame (drawn this frame, the screen cleared).
    const int overlayKey = overlayKey_;
    overlayKey_ = -1;
    const int scale = viewLayerScale(width_, height_);
    if (!texels || !palette) {
        gxm.clear(0xff000000u);
        gxm.endFrame(options_.vsync);
        return;
    }
    for (int y = 0; y < height_; ++y)
        std::memcpy(texels + y * stride, pixels + y * pitch_, static_cast<std::size_t>(width_));
    std::memcpy(palette, palette_, sizeof palette_);
    if (behind) // (its key see-through: the picture shows there)
        palette[behindKey_] &= 0x00ffffffu;
    const bool layered = layer && scale > 1 && !behind;
    if (layered) {
        // The layer's colours are the frame's; in the frame, the key lets
        // it through, the shade darkens it.
        auto* const layerPalette = static_cast<std::uint32_t*>(gxm.frameAlloc(sizeof palette_, 64));
        const int layerWidth = width_ * scale, layerHeight = height_ * scale;
        auto* const layerTexels = static_cast<std::uint8_t*>(
            gxm.frameAlloc(static_cast<std::size_t>(layerWidth) * layerHeight, 16));
        if (layerPalette && layerTexels) {
            std::memcpy(layerPalette, palette_, sizeof palette_);
            for (int y = 0; y < layerHeight; ++y)
                std::memcpy(layerTexels + y * layerWidth, layer + y * layerPitch_,
                            static_cast<std::size_t>(layerWidth));
            SceGxmTexture view;
            sceGxmTextureInitLinear(&view, layerTexels, SCE_GXM_TEXTURE_FORMAT_P8_ABGR,
                                    static_cast<unsigned>(layerWidth),
                                    static_cast<unsigned>(layerHeight), 0);
            sceGxmTextureSetPalette(&view, layerPalette);
            sceGxmTextureSetMinFilter(&view, SCE_GXM_TEXTURE_FILTER_POINT);
            sceGxmTextureSetMagFilter(&view, SCE_GXM_TEXTURE_FILTER_POINT);
            gxm.drawTexture(view, 0, 0, Gxm::kWidth, Gxm::kHeight, 0, 0, 1, 1, Gxm::Draw2D::Opaque);
        }
    }
    // Under the frame, a layer or a scene: its key lets it through, its
    // shade darkens it.
    const int seeThrough = layered ? layerKey : overlayKey;
    if (seeThrough >= 0 && seeThrough < 256) {
        palette[seeThrough] &= 0x00ffffffu;
        if (shadeIndex >= 0 && shadeIndex < 256 && shadeIndex != seeThrough)
            palette[shadeIndex] = static_cast<std::uint32_t>(shadeOpacity) << 24;
    }

    SceGxmTexture frame;
    sceGxmTextureInitLinear(&frame, texels, SCE_GXM_TEXTURE_FORMAT_P8_ABGR,
                            static_cast<unsigned>(stride), static_cast<unsigned>(height_), 0);
    sceGxmTextureSetPalette(&frame, palette);
    const SceGxmTextureFilter filter =
        options_.smooth ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
    sceGxmTextureSetMinFilter(&frame, filter);
    sceGxmTextureSetMagFilter(&frame, filter);
    sceGxmTextureSetUAddrMode(&frame, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&frame, SCE_GXM_TEXTURE_ADDR_CLAMP);

    // What of the frame is shown, and where (showPart: a part of it, at the
    // screen's height at 4:3).
    const bool part = partW_ > 0 && partX_ + partW_ <= width_ && partY_ + partH_ <= height_;
    const int fromX = part ? partX_ : 0, fromY = part ? partY_ : 0;
    const int fromW = part ? partW_ : width_, fromH = part ? partH_ : height_;
    const int toH = part ? Gxm::kHeight : dstH_;
    const int toW = part ? (Gxm::kHeight * 4 + 1) / 3 : dstW_;
    const int toX = part ? (Gxm::kWidth - toW) / 2 : dstX_;
    const int toY = part ? 0 : dstY_;

    // (The layer fills the screen; a scene cleared it.)
    bool pictureDrawn = layered || overlayKey >= 0;
    if (behind) {
        const int behindStride = textureStride(behindWidth_);
        auto* const picture = static_cast<std::uint32_t*>(
            gxm.frameAlloc(static_cast<std::size_t>(behindStride) * behindHeight_ * 4, 16));
        if (picture) {
            for (int y = 0; y < behindHeight_; ++y)
                std::memcpy(picture + y * behindStride, behind + y * behindStride_,
                            static_cast<std::size_t>(behindWidth_) * 4);
            SceGxmTexture texture;
            sceGxmTextureInitLinear(&texture, picture, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                                    static_cast<unsigned>(behindStride),
                                    static_cast<unsigned>(behindHeight_), 0);
            sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
            gxm.drawTexture(texture, 0, 0, Gxm::kWidth, Gxm::kHeight, 0, 0,
                            static_cast<float>(behindWidth_) / behindStride, 1,
                            Gxm::Draw2D::Opaque);
            pictureDrawn = true;
        }
    }
    // (Borders to blank, unless a picture fills the screen.)
    if (!pictureDrawn && (toW != Gxm::kWidth || toH != Gxm::kHeight))
        gxm.clear(0xff000000u);
    gxm.drawTexture(frame, static_cast<float>(toX), static_cast<float>(toY),
                    static_cast<float>(toW), static_cast<float>(toH),
                    static_cast<float>(fromX) / stride, static_cast<float>(fromY) / height_,
                    static_cast<float>(fromX + fromW) / stride,
                    static_cast<float>(fromY + fromH) / height_,
                    pictureDrawn ? Gxm::Draw2D::Blended : Gxm::Draw2D::Opaque);
    gxm.endFrame(options_.vsync);
}

} // namespace vita
