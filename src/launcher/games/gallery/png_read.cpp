// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/gallery/png_read.h"

#include "platform/Platform.h"

#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace engine::launcher {

namespace {

constexpr std::int64_t kMostBytes = 16 * 1024 * 1024;
constexpr std::uint32_t kMostSide = 4096;

std::uint32_t be32(const unsigned char* p)
{
    return static_cast<std::uint32_t>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

// A row's filter undone (PNG's five), `bpp` bytes a pixel.
void unfilter(int type, unsigned char* row, const unsigned char* above, std::size_t size,
              std::size_t bpp)
{
    for (std::size_t i = 0; i < size; ++i) {
        const int a = i >= bpp ? row[i - bpp] : 0, b = above[i], c = i >= bpp ? above[i - bpp] : 0;
        int add = 0;
        switch (type) {
        case 1:
            add = a;
            break;
        case 2:
            add = b;
            break;
        case 3:
            add = (a + b) / 2;
            break;
        case 4: {
            const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b),
                      pc = std::abs(p - c);
            add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            break;
        }
        default:
            break;
        }
        row[i] = static_cast<unsigned char>(row[i] + add);
    }
}

} // namespace

bool ReadPng(const std::string& path, int width, int height, int stride, std::uint32_t* out)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file || file->size() < 33 || file->size() > kMostBytes || width <= 0 || height <= 0)
        return false;
    std::vector<unsigned char> data(static_cast<std::size_t>(file->size()));
    if (!file->readExact(data.data(), data.size()))
        return false;
    static const unsigned char kSignature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (std::memcmp(data.data(), kSignature, 8) != 0 || std::memcmp(&data[12], "IHDR", 4) != 0)
        return false;
    const std::uint32_t w = be32(&data[16]), h = be32(&data[20]);
    const int depth = data[24], colour = data[25], interlace = data[28];
    const std::size_t channels = colour == 0   ? 1
                                 : colour == 2 ? 3
                                 : colour == 4 ? 2
                                 : colour == 6 ? 4
                                               : 0;
    if (w == 0 || h == 0 || w > kMostSide || h > kMostSide || depth != 8 || channels == 0 ||
        interlace != 0)
        return false;
    // Where it goes: its shape kept, in the middle.
    const auto fitW =
        static_cast<int>(std::min<std::int64_t>(width, static_cast<std::int64_t>(height) * w / h));
    const int fitH =
        std::min<int>(height, static_cast<int>(static_cast<std::int64_t>(width) * h / w));
    const int left = (width - fitW) / 2, top = (height - fitH) / 2;
    for (int y = 0; y < height; ++y)
        std::fill_n(out + static_cast<std::size_t>(y) * stride, width, 0xff000000u);

    z_stream z{};
    if (inflateInit(&z) != Z_OK)
        return false;
    const std::size_t rowSize = w * channels;
    std::vector<unsigned char> row(rowSize + 1), above(rowSize, 0);
    std::size_t got = 0; // of the row (its filter byte first)
    std::uint32_t y = 0;
    int nextOut = 0; // the next output row
    bool ok = true, ended = false;
    for (std::size_t at = 8; ok && !ended && at + 12 <= data.size();) {
        const std::uint32_t length = be32(&data[at]);
        if (length > data.size() - at - 12) {
            ok = false;
            break;
        }
        const unsigned char* type = &data[at + 4];
        if (std::memcmp(type, "IEND", 4) == 0)
            break;
        if (std::memcmp(type, "IDAT", 4) == 0) {
            z.next_in = &data[at + 8];
            z.avail_in = length;
            while (z.avail_in > 0 && y < h && ok) {
                z.next_out = &row[got];
                z.avail_out = static_cast<uInt>(row.size() - got);
                const int result = inflate(&z, Z_NO_FLUSH);
                if (result != Z_OK && result != Z_STREAM_END) {
                    ok = false;
                    break;
                }
                got = row.size() - z.avail_out;
                if (got == row.size()) {
                    if (row[0] > 4) {
                        ok = false;
                        break;
                    }
                    unfilter(row[0], &row[1], above.data(), rowSize, channels);
                    // The output rows this source row is nearest to.
                    while (nextOut < fitH &&
                           static_cast<std::uint32_t>(
                               (static_cast<std::uint64_t>(nextOut) * h + h / 2) / fitH) == y) {
                        std::uint32_t* to =
                            out + static_cast<std::size_t>(top + nextOut) * stride + left;
                        for (int x = 0; x < fitW; ++x) {
                            const unsigned char* p =
                                &row[1 + static_cast<std::size_t>(
                                             (static_cast<std::uint64_t>(x) * w + w / 2) / fitW) *
                                             channels];
                            const std::uint32_t r = p[0], g = channels >= 3 ? p[1] : p[0],
                                                b = channels >= 3 ? p[2] : p[0];
                            to[x] = 0xff000000u | b << 16 | g << 8 | r;
                        }
                        ++nextOut;
                    }
                    std::memcpy(above.data(), &row[1], rowSize);
                    got = 0;
                    ++y;
                }
                if (result == Z_STREAM_END) {
                    ended = true;
                    break;
                }
            }
        }
        at += 12 + length;
    }
    inflateEnd(&z);
    return ok && y == h;
}

} // namespace engine::launcher
