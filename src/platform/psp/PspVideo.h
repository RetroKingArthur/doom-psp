// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hardware-accelerated presentation of an 8-bit indexed framebuffer.
//
// The engine's software renderer produces a 320x200 palettised image. Instead
// of converting it to RGB on the CPU every frame, the image is bound directly
// as a GU_PSM_T8 texture and the 256-colour palette is loaded into the GE's
// colour look-up table (CLUT). The GE then performs palette expansion,
// scaling and filtering for free. Palette effects (damage flash, gamma,
// invulnerability) therefore only cost a 1 KiB CLUT upload.
//
#pragma once

#include "../Platform.h"
#include "GuContext.h"

#include <cstdint>

namespace psp {

class PspVideo final : public platform::Video
{
public:
    void configure(const platform::VideoOptions& options) override;
    bool init(int width, int height, int pitch) override;
    bool resize(int width, int height, int pitch) override;
    void displaySize(int& width, int& height) const override
    {
        width = GuContext::kScreenWidth;
        height = GuContext::kScreenHeight;
    }
    void shutdown() override;
    void setPalette(const platform::Rgb* colors) override;
    void present(const std::uint8_t* pixels) override;
    bool keepShownFrame() override;
    void presentMelting(const std::uint8_t* pixels, const int* drops, int columns,
                        int height) override;
    void captureDisplay() override;
    bool takeScreenshot() override;
    std::string screenshotNews() override;
    bool screenshotButton() const override;
    bool screenshotWanted() const override;
    std::string screenshotFolder() const override;
    void setScreenshotTag(const std::string& tag) override;
    bool drawBehind(const std::uint32_t* pixels, int width, int height, int stride,
                    int key) override;
    PresentStats lastPresentStats() const override { return presentStats_; }
    void showPart(int x, int y, int width, int height) override;

    // Where the indexed frame lands on the 480x272 screen.
    struct Layout
    {
        int srcWidth, srcHeight; // indexed frame size
        int x, y, width, height; // destination rectangle
    };
    Layout layout() const { return {srcWidth_, srcHeight_, dstX_, dstY_, dstW_, dstH_}; }

    // Current palette as ABGR8888 (256 entries).
    const std::uint32_t* palette() const { return clut_; }

    // For the next present(): draw the frame over the open 3D scene with
    // this index transparent (-1: opaque, the normal 2D path).
    void setOverlayKey(int index) { overlayKey_ = index; }
    // With the overlay: this index is drawn as see-through black (the next
    // frame only).
    void setOverlayShade(int index, int opacity)
    {
        overlayShade_ = index;
        overlayShadeOpacity_ = opacity;
    }

    bool smooth() const { return options_.smooth; }

private:
    void computeLayout();
    // drawBehind's, for the next frame.
    struct Behind
    {
        const std::uint32_t* pixels = nullptr;
        int width = 0, height = 0, stride = 0, key = -1;
    };
    Behind behind_;
    // present's, with the kept frame's columns over it (drops: none).
    void presentFrame(const std::uint8_t* pixels, const int* drops, int columns, int height);
    // keepShownFrame's columns, each moved down (into the list being made).
    void drawMelt(const int* drops, int columns, int height);

    platform::VideoOptions options_{};
    int srcWidth_ = 0;
    int srcPitch_ = 0; // (the frame's rows apart: texels, a multiple of 16)
    int srcHeight_ = 0;
    int texWidth_ = 0; // power-of-two texture dimensions
    int texHeight_ = 0;

    // Destination rectangle on the 480x272 screen.
    int dstX_ = 0, dstY_ = 0, dstW_ = 0, dstH_ = 0;
    // showPart's rectangle of the frame (partW_ 0: the whole).
    int partX_ = 0, partY_ = 0, partW_ = 0, partH_ = 0;

    bool paletteDirty_ = true;
    int overlayKey_ = -1;
    int overlayShade_ = -1;
    int overlayShadeOpacity_ = 0; // of 255
    PresentStats presentStats_;

    // CLUTs in ABGR8888 as the GE expects: 16-byte aligned; 64 keeps each on
    // its own cache lines so the writebacks are exact.
    alignas(64) std::uint32_t clut_[256] = {};
    alignas(64) std::uint32_t keyedClut_[256] = {};
};

} // namespace psp
