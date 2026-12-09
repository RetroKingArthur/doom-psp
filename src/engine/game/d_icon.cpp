// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_icon.h"

#include "core/m_png.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace engine {

namespace {

// The palette index nearest an RGB colour.
std::uint8_t nearest(const std::uint8_t* playpal, int r, int g, int b)
{
    int best = 0;
    long bestDistance = -1;
    for (int i = 0; i < 256; ++i) {
        const long dr = playpal[i * 3] - r, dg = playpal[i * 3 + 1] - g,
                   db = playpal[i * 3 + 2] - b;
        const long d = dr * dr * 3 + dg * dg * 4 + db * db * 2; // (eyes favour green)
        if (bestDistance < 0 || d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }
    return static_cast<std::uint8_t>(best);
}

} // namespace

bool D_IconFromPng(const std::uint8_t* png, std::size_t size, const std::uint8_t* playpal,
                   PlayerIcon& icon)
{
    icon = PlayerIcon();
    PngImage image;
    if (!M_DecodePng(png, size, image))
        return false;

    // The scale that fits it, its aspect kept; the drawn area centred.
    const double scale = std::min(static_cast<double>(kIconWidth) / image.width,
                                  static_cast<double>(kIconHeight) / image.height);
    const int drawnWidth =
        std::clamp(static_cast<int>(std::lround(image.width * scale)), 1, kIconWidth);
    const int drawnHeight =
        std::clamp(static_cast<int>(std::lround(image.height * scale)), 1, kIconHeight);
    const int left = (kIconWidth - drawnWidth) / 2;
    const int top = (kIconHeight - drawnHeight) / 2;

    icon.width = kIconWidth;
    icon.height = kIconHeight;
    icon.pixels.assign(kIconWidth * kIconHeight, 0);
    icon.opaque.assign(kIconWidth * kIconHeight, 0);
    for (int y = 0; y < drawnHeight; ++y) {
        // The source rows and columns this pixel covers (at least one).
        const int y0 = y * image.height / drawnHeight;
        const int y1 = std::max(y0 + 1, (y + 1) * image.height / drawnHeight);
        for (int x = 0; x < drawnWidth; ++x) {
            const int x0 = x * image.width / drawnWidth;
            const int x1 = std::max(x0 + 1, (x + 1) * image.width / drawnWidth);
            long r = 0, g = 0, b = 0, alpha = 0, count = 0;
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx) {
                    const std::uint8_t* p =
                        &image.rgba[(static_cast<std::size_t>(sy) * image.width + sx) * 4];
                    // Colour weighted by alpha: transparent edges do not darken.
                    r += p[0] * p[3];
                    g += p[1] * p[3];
                    b += p[2] * p[3];
                    alpha += p[3];
                    ++count;
                }
            const std::size_t at = static_cast<std::size_t>(top + y) * kIconWidth + left + x;
            if (alpha * 2 < 255 * count)
                continue; // (under half covered: transparent)
            icon.opaque[at] = 1;
            icon.pixels[at] = nearest(playpal, static_cast<int>(r / alpha),
                                      static_cast<int>(g / alpha), static_cast<int>(b / alpha));
        }
    }
    return true;
}

std::vector<std::uint8_t> D_PackIcon(const PlayerIcon& icon)
{
    std::vector<std::uint8_t> data;
    if (icon.width <= 0 || icon.height <= 0)
        return data;
    const std::size_t n = static_cast<std::size_t>(icon.width) * icon.height;
    data.push_back(static_cast<std::uint8_t>(icon.width));
    data.push_back(static_cast<std::uint8_t>(icon.height));
    const std::size_t maskAt = data.size();
    data.resize(maskAt + (n + 7) / 8, 0);
    for (std::size_t i = 0; i < n; ++i)
        if (icon.opaque[i]) {
            data[maskAt + i / 8] |= static_cast<std::uint8_t>(1u << (i % 8));
            data.push_back(icon.pixels[i]);
        }
    return data;
}

bool D_UnpackIcon(const std::uint8_t* data, std::size_t size, PlayerIcon& icon)
{
    icon = PlayerIcon();
    if (size < 2 || data[0] == 0 || data[1] == 0 || data[0] > kIconWidth || data[1] > kIconHeight)
        return false;
    const int width = data[0], height = data[1];
    const std::size_t n = static_cast<std::size_t>(width) * height;
    const std::size_t maskBytes = (n + 7) / 8;
    if (size < 2 + maskBytes)
        return false;
    std::size_t next = 2 + maskBytes;
    PlayerIcon out;
    out.width = width;
    out.height = height;
    out.pixels.assign(n, 0);
    out.opaque.assign(n, 0);
    for (std::size_t i = 0; i < n; ++i)
        if (data[2 + i / 8] & (1u << (i % 8))) {
            if (next >= size)
                return false;
            out.opaque[i] = 1;
            out.pixels[i] = data[next++];
        }
    if (next != size)
        return false;
    icon = std::move(out);
    return true;
}

std::vector<std::uint8_t> D_IconPatch(const PlayerIcon& icon)
{
    // patch_t: width, height, left and top offsets (shorts), a column
    // offset (int) each column, then each column's posts (top, length, a
    // pad byte, the pixels, a pad byte), ended by 0xff.
    std::vector<std::uint8_t> patch;
    if (icon.width <= 0 || icon.height <= 0)
        return patch;
    auto put16 = [&patch](int v) {
        patch.push_back(static_cast<std::uint8_t>(v));
        patch.push_back(static_cast<std::uint8_t>(v >> 8));
    };
    put16(icon.width);
    put16(icon.height);
    put16(0);
    put16(0);
    const std::size_t offsetsAt = patch.size();
    patch.resize(offsetsAt + static_cast<std::size_t>(icon.width) * 4);
    for (int x = 0; x < icon.width; ++x) {
        const auto offset = static_cast<std::uint32_t>(patch.size());
        std::memcpy(&patch[offsetsAt + static_cast<std::size_t>(x) * 4], &offset, 4);
        for (int y = 0; y < icon.height;) {
            if (!icon.opaque[static_cast<std::size_t>(y) * icon.width + x]) {
                ++y;
                continue;
            }
            int run = 0;
            while (y + run < icon.height &&
                   icon.opaque[static_cast<std::size_t>(y + run) * icon.width + x])
                ++run;
            patch.push_back(static_cast<std::uint8_t>(y));
            patch.push_back(static_cast<std::uint8_t>(run));
            patch.push_back(0);
            for (int i = 0; i < run; ++i)
                patch.push_back(icon.pixels[static_cast<std::size_t>(y + i) * icon.width + x]);
            patch.push_back(0);
            y += run;
        }
        patch.push_back(0xff);
    }
    return patch;
}

} // namespace engine
