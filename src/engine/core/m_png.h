// SPDX-License-Identifier: GPL-2.0-or-later
//
// Reading PNG pictures (players' icons, from the Memory Stick): greyscale,
// RGB, palette, with or without alpha, 1 to 8 bits a sample, not
// interlaced. The compressed data is inflated with zlib.
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace engine {

struct PngImage
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba; // width x height, 4 bytes a pixel
};

// False (and `image` empty) if `data` is not a PNG this can read, or is
// larger than kPngMaxPixels.
bool M_DecodePng(const std::uint8_t* data, std::size_t size, PngImage& image);

// Pictures larger than this are refused (an icon is small; this keeps a
// stray photo from filling the PSP's memory).
constexpr int kPngMaxPixels = 1024 * 1024;

} // namespace engine
