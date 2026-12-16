// SPDX-License-Identifier: GPL-2.0-or-later
//
// PNG pictures read back (the gallery's screenshots, any other PNG of the
// folder): 8 bits a channel, grey, RGB, either with alpha, not interlaced.
// A row at a time (little memory), made to fit a size of its own.
//
#pragma once

#include <cstdint>
#include <string>

namespace engine::launcher {

// The picture at `path`, fitted into width x height (its shape kept, black
// round it), as 0xAABBGGRR pixels, `stride` a row. false: not one this
// reads (out left as it was where it stopped).
bool ReadPng(const std::string& path, int width, int height, int stride, std::uint32_t* out);

} // namespace engine::launcher
