// SPDX-License-Identifier: GPL-2.0-or-later
//
// The engine's 8-bit frame on the Vita's 960x544 screen: copied into a
// paletted texture (P8), the GPU looking its colours up, scaling and
// smoothing it. A palette change (a damage flash, gamma) is 1 KiB written.
//
// The frames are the PSP's (320x200, 432x200 wide, 480x272 NATIVE: twice
// over to the screen, nothing lost).
//
#pragma once

#include "../Platform.h"

#include <cstdint>

struct vita2d_texture;

namespace vita {

class VitaVideo final : public platform::Video
{
public:
    ~VitaVideo() override;

    void configure(const platform::VideoOptions& options) override;
    bool init(int width, int height, int pitch) override;
    bool resize(int width, int height, int pitch) override;
    void shutdown() override;
    void setPalette(const platform::Rgb* colors) override;
    void present(const std::uint8_t* pixels) override;
    void showPart(int x, int y, int width, int height) override;
    bool drawBehind(const std::uint32_t* pixels, int width, int height, int stride,
                    int key) override;
    PresentStats lastPresentStats() const override { return stats_; }

private:
    void computeLayout();
    void freeTextures();

    platform::VideoOptions options_{};
    int width_ = 0, height_ = 0, pitch_ = 0;
    // Where the frame is shown on the screen.
    int dstX_ = 0, dstY_ = 0, dstW_ = 0, dstH_ = 0;
    // showPart's rectangle of the frame (partW_ 0: the whole).
    int partX_ = 0, partY_ = 0, partW_ = 0, partH_ = 0;

    vita2d_texture* frame_ = nullptr;
    // drawBehind's picture (512 x 512, full colour), for the next frame.
    vita2d_texture* behind_ = nullptr;
    int behindWidth_ = 0, behindHeight_ = 0, behindKey_ = -1;
    bool behindPending_ = false;

    std::uint32_t palette_[256] = {}; // 0xAABBGGRR, as the texture's
    PresentStats stats_;
};

} // namespace vita
