// SPDX-License-Identifier: GPL-2.0-or-later
//
// PNG images for the system (a save's icon and background).

#pragma once

#include <cstdint>
#include <vector>

namespace psp {

// The middle of `rgb` (width x height, 3 bytes a pixel) at the aspect of
// `outWidth` x `outHeight`, scaled to that size (each output pixel the
// average of the source pixels it covers), as a PNG file; empty on
// failure. Made a row at a time, in little memory (the PSP-1000 has
// little left while a big level is loaded).
std::vector<std::uint8_t> fitPng(const std::uint8_t* rgb, int width, int height, int outWidth,
                                 int outHeight);

} // namespace psp
