// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaVideo.h"

#include "VitaGpu.h"

#include <psp2/kernel/processmgr.h>
#include <vita2d.h>

#include <algorithm>
#include <cstring>

namespace vita {

namespace {
constexpr int kBehindSize = 512; // drawBehind's pictures: at most 512 x 512
} // namespace

VitaVideo::~VitaVideo()
{
    shutdown();
}

void VitaVideo::configure(const platform::VideoOptions& options)
{
    options_ = options;
    vita2d_set_vblank_wait(options_.vsync ? 1 : 0);
    if (frame_) {
        const SceGxmTextureFilter filter =
            options_.smooth ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
        vita2d_texture_set_filters(frame_, filter, filter);
    }
    computeLayout();
}

bool VitaVideo::init(int width, int height, int pitch)
{
    gpu::init();
    vita2d_set_vblank_wait(options_.vsync ? 1 : 0);
    return resize(width, height, pitch);
}

bool VitaVideo::resize(int width, int height, int pitch)
{
    if (width <= 0 || height <= 0 || pitch < width)
        return false;
    if (frame_ && width == width_ && height == height_) {
        pitch_ = pitch;
        return true;
    }
    freeTextures();
    frame_ = vita2d_create_empty_texture_format(static_cast<unsigned>(width),
                                                static_cast<unsigned>(height),
                                                SCE_GXM_TEXTURE_FORMAT_P8_ABGR);
    if (!frame_)
        return false;
    width_ = width;
    height_ = height;
    pitch_ = pitch;
    configure(options_); // (the new texture's filter, the layout)
    return true;
}

void VitaVideo::freeTextures()
{
    if (!frame_ && !behind_)
        return;
    // (Not while the GPU may still read them.)
    vita2d_wait_rendering_done();
    if (frame_)
        vita2d_free_texture(frame_);
    if (behind_)
        vita2d_free_texture(behind_);
    frame_ = behind_ = nullptr;
}

void VitaVideo::shutdown()
{
    freeTextures();
}

void VitaVideo::computeLayout()
{
    constexpr int sw = gpu::kScreenWidth;
    constexpr int sh = gpu::kScreenHeight;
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
    if (!behind_) {
        behind_ = vita2d_create_empty_texture(kBehindSize, kBehindSize);
        if (!behind_)
            return false;
        vita2d_texture_set_filters(behind_, SCE_GXM_TEXTURE_FILTER_LINEAR,
                                   SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
    // (Copied now: the frame before is drawn, the texture free. The
    // caller's pixels need not outlive this call.)
    vita2d_wait_rendering_done();
    auto* const to = static_cast<std::uint32_t*>(vita2d_texture_get_datap(behind_));
    const unsigned toStride = vita2d_texture_get_stride(behind_) / 4;
    for (int y = 0; y < height; ++y)
        std::memcpy(to + y * toStride, pixels + y * stride, static_cast<std::size_t>(width) * 4);
    behindWidth_ = width;
    behindHeight_ = height;
    behindKey_ = key;
    behindPending_ = true;
    return true;
}

void VitaVideo::present(const std::uint8_t* pixels)
{
    if (!frame_)
        return;
    // The texture is written while the GPU draws nothing from it: the frame
    // before finished first (a quad or two: soon).
    const std::uint64_t waitStart = sceKernelGetProcessTimeWide();
    vita2d_wait_rendering_done();
    stats_.gpuWaitMicros = static_cast<std::uint32_t>(sceKernelGetProcessTimeWide() - waitStart);

    auto* const to = static_cast<std::uint8_t*>(vita2d_texture_get_datap(frame_));
    const unsigned toStride = vita2d_texture_get_stride(frame_);
    for (int y = 0; y < height_; ++y)
        std::memcpy(to + y * toStride, pixels + y * pitch_, static_cast<std::size_t>(width_));

    const bool behind = behindPending_;
    behindPending_ = false;
    auto* const palette = static_cast<std::uint32_t*>(vita2d_texture_get_palette(frame_));
    std::memcpy(palette, palette_, sizeof palette_);
    if (behind) // (its key see-through: the picture shows there)
        palette[behindKey_] &= 0x00ffffffu;

    // What of the frame is shown, and where (showPart: a part of it, at the
    // screen's height at 4:3).
    const bool part = partW_ > 0 && partX_ + partW_ <= width_ && partY_ + partH_ <= height_;
    const int fromX = part ? partX_ : 0, fromY = part ? partY_ : 0;
    const int fromW = part ? partW_ : width_, fromH = part ? partH_ : height_;
    const int toH = part ? gpu::kScreenHeight : dstH_;
    const int toW = part ? (gpu::kScreenHeight * 4 + 1) / 3 : dstW_;
    const int toX = part ? (gpu::kScreenWidth - toW) / 2 : dstX_;
    const int toY = part ? 0 : dstY_;

    vita2d_start_drawing();
    vita2d_clear_screen();
    if (behind)
        vita2d_draw_texture_part_scale(
            behind_, 0, 0, 0, 0, static_cast<float>(behindWidth_),
            static_cast<float>(behindHeight_),
            static_cast<float>(gpu::kScreenWidth) / static_cast<float>(behindWidth_),
            static_cast<float>(gpu::kScreenHeight) / static_cast<float>(behindHeight_));
    vita2d_draw_texture_part_scale(frame_, static_cast<float>(toX), static_cast<float>(toY),
                                   static_cast<float>(fromX), static_cast<float>(fromY),
                                   static_cast<float>(fromW), static_cast<float>(fromH),
                                   static_cast<float>(toW) / static_cast<float>(fromW),
                                   static_cast<float>(toH) / static_cast<float>(fromH));
    vita2d_end_drawing();
    vita2d_swap_buffers();
}

} // namespace vita
