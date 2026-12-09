// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspPng.h"

#include <zlib.h>

#include <algorithm>

namespace psp {

namespace {

void put32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(v >> shift));
}

// A chunk: its type and data, from `start` (its data already in `out`
// after the length and type left for it), closed with its CRC.
void closeChunk(std::vector<std::uint8_t>& out, std::size_t start)
{
    const auto length = static_cast<std::uint32_t>(out.size() - start - 8);
    for (int i = 0; i < 4; ++i)
        out[start + i] = static_cast<std::uint8_t>(length >> (24 - 8 * i));
    const auto crc = crc32(0, &out[start + 4], static_cast<uInt>(out.size() - start - 4));
    put32(out, static_cast<std::uint32_t>(crc));
}

std::size_t openChunk(std::vector<std::uint8_t>& out, const char* type)
{
    const std::size_t start = out.size();
    put32(out, 0); // (the length, when closed)
    out.insert(out.end(), type, type + 4);
    return start;
}

// Output row y of the picture fitted (see fitPng) into `row`.
void fitRow(const std::uint8_t* rgb, int width, int height, int outWidth, int outHeight, int y,
            std::uint8_t* row)
{
    // The largest middle part at the output's aspect.
    double cropW = width;
    double cropH = static_cast<double>(width) * outHeight / outWidth;
    if (cropH > height) {
        cropH = height;
        cropW = static_cast<double>(height) * outWidth / outHeight;
    }
    const double left = (width - cropW) / 2;
    const double top = (height - cropH) / 2;
    const int y0 = static_cast<int>(top + cropH * y / outHeight);
    const int y1 = std::max(y0 + 1, static_cast<int>(top + cropH * (y + 1) / outHeight));
    for (int x = 0; x < outWidth; ++x) {
        const int x0 = static_cast<int>(left + cropW * x / outWidth);
        const int x1 = std::max(x0 + 1, static_cast<int>(left + cropW * (x + 1) / outWidth));
        int sum[3] = {};
        int n = 0;
        for (int sy = y0; sy < std::min(y1, height); ++sy)
            for (int sx = x0; sx < std::min(x1, width); ++sx) {
                const std::uint8_t* p = rgb + (static_cast<std::size_t>(sy) * width + sx) * 3;
                for (int c = 0; c < 3; ++c)
                    sum[c] += p[c];
                ++n;
            }
        for (int c = 0; c < 3; ++c)
            row[x * 3 + c] = static_cast<std::uint8_t>(n ? sum[c] / n : 0);
    }
}

} // namespace

std::vector<std::uint8_t> fitPng(const std::uint8_t* rgb, int width, int height, int outWidth,
                                 int outHeight)
{
    std::vector<std::uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::size_t start = openChunk(png, "IHDR");
    put32(png, static_cast<std::uint32_t>(outWidth));
    put32(png, static_cast<std::uint32_t>(outHeight));
    png.insert(png.end(), {8, 2, 0, 0, 0}); // 8-bit RGB
    closeChunk(png, start);

    // The rows, each after a filter byte (0: none), packed as they are
    // made (zlib's small window: ~40 KiB).
    z_stream z{};
    if (deflateInit2(&z, 6, Z_DEFLATED, 12, 5, Z_DEFAULT_STRATEGY) != Z_OK)
        return {};
    start = openChunk(png, "IDAT");
    std::vector<std::uint8_t> row(1 + static_cast<std::size_t>(outWidth) * 3);
    bool ok = true;
    for (int y = 0; y < outHeight && ok; ++y) {
        row[0] = 0;
        fitRow(rgb, width, height, outWidth, outHeight, y, row.data() + 1);
        z.next_in = row.data();
        z.avail_in = static_cast<uInt>(row.size());
        const int flush = y + 1 == outHeight ? Z_FINISH : Z_NO_FLUSH;
        int result = Z_OK;
        do {
            constexpr std::size_t kStep = 4096;
            const std::size_t before = png.size();
            png.resize(before + kStep);
            z.next_out = png.data() + before;
            z.avail_out = static_cast<uInt>(kStep);
            result = deflate(&z, flush);
            png.resize(png.size() - z.avail_out);
        } while (result == Z_OK && (z.avail_in > 0 || flush == Z_FINISH));
        ok = flush == Z_FINISH ? result == Z_STREAM_END : result == Z_OK;
    }
    deflateEnd(&z);
    if (!ok)
        return {};
    closeChunk(png, start);
    closeChunk(png, openChunk(png, "IEND"));
    return png;
}

} // namespace psp
