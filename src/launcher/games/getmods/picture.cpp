// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/getmods/picture.h"

#include "launcher/games/wad_reader.h"
#include "platform/Platform.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

namespace engine::launcher {

namespace {

constexpr std::size_t kLumpMost = 1024 * 1024, kPalette = 768;
constexpr int kSideMost = 1280;
constexpr char kMagic[8] = {'M', 'O', 'D', 'P', 'I', 'C', '1', '\n'};

std::uint32_t le16(const std::uint8_t* p)
{
    return p[0] | static_cast<std::uint32_t>(p[1]) << 8;
}
std::uint32_t le32(const std::uint8_t* p)
{
    return le16(p) | le16(p + 2) << 16;
}

std::string folder()
{
    return platform::fileSystem().saveDirectory() + "PICTURES/";
}

// A patch's columns as rows of palette indices (0 where it has none).
bool unpackPatch(const std::vector<std::uint8_t>& patch, int& width, int& height,
                 std::vector<std::uint8_t>& rows)
{
    if (patch.size() < 8)
        return false;
    width = static_cast<int>(le16(&patch[0]));
    height = static_cast<int>(le16(&patch[2]));
    if (width < 16 || height < 16 || width > kSideMost || height > kSideMost ||
        patch.size() < 8 + static_cast<std::size_t>(width) * 4)
        return false;
    rows.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
    bool any = false;
    for (int x = 0; x < width; ++x) {
        std::size_t at = le32(&patch[8 + static_cast<std::size_t>(x) * 4]);
        // (Each post on: never more of them than bytes.)
        while (at + 4 <= patch.size() && patch[at] != 0xff) {
            const int top = patch[at], length = patch[at + 1];
            if (at + 4 + static_cast<std::size_t>(length) > patch.size())
                break;
            for (int i = 0; i < length && top + i < height; ++i)
                rows[static_cast<std::size_t>((top + i) * width + x)] =
                    patch[at + 3 + static_cast<std::size_t>(i)];
            any = any || length > 0;
            at += 4 + static_cast<std::size_t>(length);
        }
    }
    return any;
}

} // namespace

ModPicture MakePicture(const std::vector<std::uint8_t>& lump,
                       const std::vector<std::uint8_t>& playpal)
{
    constexpr int W = ModPicture::kWidth, H = ModPicture::kHeight;
    ModPicture picture;
    if (playpal.size() < kPalette)
        return picture;
    int width = 320, height = 200;
    std::vector<std::uint8_t> rows;
    if (lump.size() == 320 * 200)
        rows = lump;
    else if (!unpackPatch(lump, width, height, rows))
        return picture;
    // Wider than the screen: its middle (as the game shows it).
    const int shown = std::min(width, std::max(16, height * 8 / 5));
    const int left = (width - shown) / 2;
    picture.pixels.resize(static_cast<std::size_t>(W) * H);
    for (int y = 0; y < H; ++y) {
        const int y0 = y * height / H, y1 = std::max(y0 + 1, (y + 1) * height / H);
        for (int x = 0; x < W; ++x) {
            const int x0 = x * shown / W, x1 = std::max(x0 + 1, (x + 1) * shown / W);
            std::array<unsigned, 3> sum{};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx) {
                    const std::uint8_t* c =
                        &playpal[static_cast<std::size_t>(
                                     rows[static_cast<std::size_t>(sy * width + left + sx)]) *
                                 3];
                    for (std::size_t i = 0; i < 3; ++i)
                        sum[i] += c[i];
                }
            const auto n = static_cast<unsigned>((y1 - y0) * (x1 - x0));
            picture.pixels[static_cast<std::size_t>(y * W + x)] = static_cast<std::uint16_t>(
                (sum[0] / n) >> 3 | ((sum[1] / n) >> 2) << 5 | ((sum[2] / n) >> 3) << 11);
        }
    }
    return picture;
}

ModPicture PictureOf(const std::vector<std::string>& wads, const std::vector<std::uint8_t>& playpal)
{
    std::vector<std::uint8_t> lump, palette;
    for (auto wad = wads.rbegin(); wad != wads.rend(); ++wad) {
        WadReader reader(*wad);
        if (lump.empty() && reader.size("TITLEPIC") <= kLumpMost)
            lump = reader.read("TITLEPIC");
        if (lump.empty() && reader.size("INTERPIC") <= kLumpMost)
            lump = reader.read("INTERPIC"); // (the BFG Edition's Doom has no TITLEPIC)
        if (palette.empty() && reader.size("PLAYPAL") <= 14 * kPalette * 2)
            palette = reader.read("PLAYPAL");
    }
    return MakePicture(lump, palette.size() >= kPalette ? palette : playpal);
}

// ---------------------------------------------------------------------------

struct PictureStream::Inflater
{
    z_stream z{};
    bool ok;
    Inflater() : ok(inflateInit2(&z, -MAX_WBITS) == Z_OK) {}
    ~Inflater()
    {
        if (ok)
            inflateEnd(&z);
    }
    Inflater(const Inflater&) = delete;
    Inflater& operator=(const Inflater&) = delete;
};

PictureStream::PictureStream(const PicturePlace& place, std::vector<std::uint8_t> playpal)
    : place_(place), playpal_(std::move(playpal))
{
    lump_.resize(std::min<std::size_t>(place_.size, kLumpMost));
    playpal_.resize(kPalette);
}

PictureStream::~PictureStream() = default;

bool PictureStream::take(const char* data, std::size_t size)
{
    const auto* from = reinterpret_cast<const std::uint8_t*>(data);
    while (size > 0 && !headDone_) {
        head_.push_back(*from++);
        --size;
        if (head_.size() == 30) {
            const std::uint32_t method = le16(&head_[8]);
            if (le32(&head_[0]) != 0x04034b50 || (method != 0 && method != 8))
                return false;
            stored_ = method == 0;
            skip_ = 30 + le16(&head_[26]) + le16(&head_[28]);
            if (!stored_) {
                inflater_ = std::make_unique<Inflater>();
                if (!inflater_->ok)
                    return false;
            }
        }
        headDone_ = head_.size() >= 30 && head_.size() == skip_;
    }
    if (size == 0 || ended_)
        return true;
    if (stored_)
        return unpacked(from, size);
    z_stream& z = inflater_->z;
    z.next_in = const_cast<Bytef*>(from); // (zlib's is not const: not written)
    z.avail_in = static_cast<uInt>(size);
    std::array<std::uint8_t, 8192> out;
    while (true) {
        z.next_out = out.data();
        z.avail_out = static_cast<uInt>(out.size());
        const int result = inflate(&z, Z_NO_FLUSH);
        if (result == Z_BUF_ERROR)
            return true; // (all of it used)
        if (result != Z_OK && result != Z_STREAM_END)
            return false;
        unpacked(out.data(), out.size() - z.avail_out);
        ended_ = result == Z_STREAM_END;
        if (ended_ || (z.avail_in == 0 && z.avail_out > 0))
            return true;
    }
}

// The WAD's bytes from at_ on: those of the picture and the palette kept.
bool PictureStream::unpacked(const std::uint8_t* data, std::size_t size)
{
    const auto keep = [&](std::uint64_t where, std::vector<std::uint8_t>& into, std::size_t& got) {
        const std::uint64_t from = std::max(where, at_);
        const std::uint64_t to = std::min<std::uint64_t>(where + into.size(), at_ + size);
        if (from >= to)
            return;
        std::memcpy(&into[static_cast<std::size_t>(from - where)], data + (from - at_),
                    static_cast<std::size_t>(to - from));
        got += static_cast<std::size_t>(to - from);
    };
    keep(place_.at, lump_, lumpGot_);
    if (place_.palette >= 0)
        keep(static_cast<std::uint64_t>(place_.palette), playpal_, paletteGot_);
    at_ += size;
    return true;
}

ModPicture PictureStream::picture() const
{
    if (lump_.empty() || lumpGot_ != lump_.size() ||
        (place_.palette >= 0 && paletteGot_ != kPalette))
        return {};
    return MakePicture(lump_, playpal_);
}

// ---------------------------------------------------------------------------

bool ReadKeptPicture(const std::string& name, ModPicture& picture)
{
    auto file = platform::fileSystem().open(folder() + name + ".pic", platform::File::Mode::Read);
    char magic[sizeof(kMagic)];
    std::vector<std::uint16_t> pixels(static_cast<std::size_t>(ModPicture::kWidth) *
                                      ModPicture::kHeight);
    if (!file || !file->readExact(magic, sizeof(magic)) ||
        std::memcmp(magic, kMagic, sizeof(magic)) != 0 ||
        !file->readExact(pixels.data(), pixels.size() * sizeof(pixels[0])))
        return false;
    picture.pixels = std::move(pixels);
    return true;
}

void KeepPicture(const std::string& name, const ModPicture& picture)
{
    auto& files = platform::fileSystem();
    files.makeDirectory(folder());
    const std::string path = folder() + name + ".pic";
    const std::size_t bytes = picture.pixels.size() * sizeof(picture.pixels[0]);
    auto file = files.open(path, platform::File::Mode::Write);
    if (!file)
        return;
    const bool whole = file->write(kMagic, sizeof(kMagic)) == sizeof(kMagic) &&
                       file->write(picture.pixels.data(), bytes) == bytes;
    file.reset();
    if (!whole)
        files.remove(path); // (the stick is full: made again another time)
}

void ForgetPicture(const std::string& name)
{
    if (HasKeptPicture(name))
        platform::fileSystem().remove(folder() + name + ".pic");
}

bool HasKeptPicture(const std::string& name)
{
    return platform::fileSystem().exists(folder() + name + ".pic");
}

} // namespace engine::launcher
