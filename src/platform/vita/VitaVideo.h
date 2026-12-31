// SPDX-License-Identifier: GPL-2.0-or-later
//
// The engine's 8-bit frame on the Vita's 960x544 screen (Gxm): each frame
// copied into its part of the GPU's ring as a paletted texture (P8), the
// GPU looking its colours up, scaling and smoothing it. The CPU writes the
// next frame's copy while the GPU still draws this one: nothing waits.
//
#pragma once

#include "../Platform.h"
#include "Gxm.h"

#include <cstdint>

namespace vita {

class VitaVideo final : public platform::Video
{
public:
    void configure(const platform::VideoOptions& options) override;
    bool init(int width, int height, int pitch) override;
    bool resize(int width, int height, int pitch) override;
    void displaySize(int& width, int& height) const override
    {
        width = Gxm::kWidth;
        height = Gxm::kHeight;
    }
    void shutdown() override {}
    void setPalette(const platform::Rgb* colors) override;
    void present(const std::uint8_t* pixels) override;
    void showPart(int x, int y, int width, int height) override;
    bool drawBehind(const std::uint32_t* pixels, int width, int height, int stride,
                    int key) override;
    PresentStats lastPresentStats() const override { return stats_; }
    int viewLayerScale(int frameWidth, int frameHeight) const override;
    void setViewLayer(const std::uint8_t* pixels, int pitch, int key) override;
    void setViewShade(int index, int opacity) override;

    // Where the frame lands on the screen (a 3D scene's window is scaled as
    // it is).
    struct Layout
    {
        int srcWidth, srcHeight; // the frame
        int x, y, width, height; // on the screen
    };
    Layout layout() const { return {width_, height_, dstX_, dstY_, dstW_, dstH_}; }
    // For the next present(): a 3D scene this frame drew under it, the
    // frame's `key` index see-through (VitaRenderer3D).
    void setOverlayKey(int key) { overlayKey_ = key; }
    // The frame's palette (0xAABBGGRR, 256 entries).
    const std::uint32_t* palette() const { return palette_; }

private:
    void computeLayout();

    platform::VideoOptions options_{};
    int width_ = 0, height_ = 0, pitch_ = 0;
    // Where the frame is shown on the screen.
    int dstX_ = 0, dstY_ = 0, dstW_ = 0, dstH_ = 0;
    // showPart's rectangle of the frame (partW_ 0: the whole).
    int partX_ = 0, partY_ = 0, partW_ = 0, partH_ = 0;

    // drawBehind's picture, for the next frame (0xAABBGGRR).
    const std::uint32_t* behind_ = nullptr;
    int behindWidth_ = 0, behindHeight_ = 0, behindStride_ = 0, behindKey_ = -1;

    // setViewLayer's, for the next frame: the view at the screen's size.
    const std::uint8_t* layer_ = nullptr;
    int layerPitch_ = 0, layerKey_ = -1;
    int shadeIndex_ = -1, shadeOpacity_ = 0;
    int overlayKey_ = -1;

    alignas(64) std::uint32_t palette_[256] = {}; // 0xAABBGGRR
    PresentStats stats_;
    int framesSinceTick_ = 0; // (present: the system told the game runs)
};

} // namespace vita
