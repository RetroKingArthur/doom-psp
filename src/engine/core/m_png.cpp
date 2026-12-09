// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/m_png.h"

#include <zlib.h>

#include <algorithm>

#include <cstdlib>
#include <cstring>

namespace engine {

namespace {

std::uint32_t be32(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

// The Paeth predictor (PNG filter 4).
int paeth(int a, int b, int c)
{
    const int p = a + b - c;
    const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

} // namespace

bool M_DecodePng(const std::uint8_t* data, std::size_t size, PngImage& image)
{
    image = PngImage();
    static const std::uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (size < 8 || std::memcmp(data, kSignature, 8) != 0)
        return false;

    int width = 0, height = 0, depth = 0, colorType = -1;
    std::vector<std::uint8_t> palette; // RGBA, from PLTE and tRNS
    std::vector<std::uint8_t> compressed;
    int transparentGrey = -1; // tRNS of a greyscale picture
    std::uint8_t transparentRgb[6] = {};
    bool hasTransparentRgb = false;

    for (std::size_t at = 8; at + 12 <= size;) {
        const std::uint32_t length = be32(data + at);
        if (length > size - at - 12)
            return false;
        const std::uint8_t* type = data + at + 4;
        const std::uint8_t* body = data + at + 8;
        if (std::memcmp(type, "IHDR", 4) == 0 && length >= 13) {
            width = static_cast<int>(be32(body));
            height = static_cast<int>(be32(body + 4));
            depth = body[8];
            colorType = body[9];
            if (body[10] != 0 || body[11] != 0 || body[12] != 0)
                return false; // (another compression or filter method, or interlaced)
        } else if (std::memcmp(type, "PLTE", 4) == 0) {
            palette.clear();
            for (std::uint32_t i = 0; i + 2 < length; i += 3)
                palette.insert(palette.end(), {body[i], body[i + 1], body[i + 2], 255});
        } else if (std::memcmp(type, "tRNS", 4) == 0) {
            if (colorType == 3)
                for (std::uint32_t i = 0; i < length && i * 4 + 3 < palette.size(); ++i)
                    palette[i * 4 + 3] = body[i];
            else if (colorType == 0 && length >= 2)
                transparentGrey = body[0] << 8 | body[1];
            else if (colorType == 2 && length >= 6) {
                std::memcpy(transparentRgb, body, 6);
                hasTransparentRgb = true;
            }
        } else if (std::memcmp(type, "IDAT", 4) == 0) {
            compressed.insert(compressed.end(), body, body + length);
        } else if (std::memcmp(type, "IEND", 4) == 0) {
            break;
        }
        at += 12 + length;
    }

    // Samples a pixel: greyscale 1, RGB 3, palette 1, grey+alpha 2, RGBA 4.
    int samples = 0;
    switch (colorType) {
    case 0:
        samples = 1;
        break;
    case 2:
        samples = 3;
        break;
    case 3:
        samples = 1;
        break;
    case 4:
        samples = 2;
        break;
    case 6:
        samples = 4;
        break;
    default:
        return false;
    }
    const bool depthOk = depth == 8 || ((colorType == 0 || colorType == 3) &&
                                        (depth == 1 || depth == 2 || depth == 4));
    if (!depthOk || width <= 0 || height <= 0 ||
        static_cast<long long>(width) * height > kPngMaxPixels ||
        (colorType == 3 && palette.empty()))
        return false;

    const std::size_t stride = (static_cast<std::size_t>(width) * samples * depth + 7) / 8;
    std::vector<std::uint8_t> raw((stride + 1) * static_cast<std::size_t>(height));
    auto rawSize = static_cast<uLongf>(raw.size());
    if (uncompress(raw.data(), &rawSize, compressed.data(),
                   static_cast<uLong>(compressed.size())) != Z_OK ||
        rawSize != raw.size())
        return false;

    // Unfilter the scanlines in place.
    const std::size_t bpp = std::max<std::size_t>(1, static_cast<std::size_t>(samples) * depth / 8);
    for (int y = 0; y < height; ++y) {
        std::uint8_t* line = &raw[static_cast<std::size_t>(y) * (stride + 1)];
        const std::uint8_t filter = line[0];
        std::uint8_t* cur = line + 1;
        const std::uint8_t* prev = y ? cur - (stride + 1) : nullptr;
        for (std::size_t x = 0; x < stride; ++x) {
            const int a = x >= bpp ? cur[x - bpp] : 0;
            const int b = prev ? prev[x] : 0;
            const int c = prev && x >= bpp ? prev[x - bpp] : 0;
            switch (filter) {
            case 0:
                break;
            case 1:
                cur[x] = static_cast<std::uint8_t>(cur[x] + a);
                break;
            case 2:
                cur[x] = static_cast<std::uint8_t>(cur[x] + b);
                break;
            case 3:
                cur[x] = static_cast<std::uint8_t>(cur[x] + (a + b) / 2);
                break;
            case 4:
                cur[x] = static_cast<std::uint8_t>(cur[x] + paeth(a, b, c));
                break;
            default:
                return false;
            }
        }
    }

    image.width = width;
    image.height = height;
    image.rgba.resize(static_cast<std::size_t>(width) * height * 4);
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* line = &raw[static_cast<std::size_t>(y) * (stride + 1) + 1];
        for (int x = 0; x < width; ++x) {
            std::uint8_t* out = &image.rgba[(static_cast<std::size_t>(y) * width + x) * 4];
            if (depth < 8) {
                // Packed samples, the first in the high bits.
                const int bit = x * depth;
                const int value = (line[bit / 8] >> (8 - depth - bit % 8)) & ((1 << depth) - 1);
                if (colorType == 3) {
                    const std::size_t i = static_cast<std::size_t>(value) * 4;
                    if (i + 3 >= palette.size())
                        return false;
                    std::memcpy(out, &palette[i], 4);
                } else {
                    const auto grey = static_cast<std::uint8_t>(value * 255 / ((1 << depth) - 1));
                    out[0] = out[1] = out[2] = grey;
                    out[3] = value == transparentGrey ? 0 : 255;
                }
                continue;
            }
            const std::uint8_t* s = line + static_cast<std::size_t>(x) * samples;
            switch (colorType) {
            case 0:
                out[0] = out[1] = out[2] = s[0];
                out[3] = s[0] == transparentGrey ? 0 : 255;
                break;
            case 2:
                out[0] = s[0];
                out[1] = s[1];
                out[2] = s[2];
                out[3] = hasTransparentRgb && s[0] == transparentRgb[1] &&
                                 s[1] == transparentRgb[3] && s[2] == transparentRgb[5]
                             ? 0
                             : 255;
                break;
            case 3: {
                const std::size_t i = static_cast<std::size_t>(s[0]) * 4;
                if (i + 3 >= palette.size())
                    return false;
                std::memcpy(out, &palette[i], 4);
                break;
            }
            case 4:
                out[0] = out[1] = out[2] = s[0];
                out[3] = s[1];
                break;
            default:
                std::memcpy(out, s, 4);
                break;
            }
        }
    }
    return true;
}

} // namespace engine
