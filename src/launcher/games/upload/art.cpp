// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/upload/art.h"

#include "launcher/games/wad_reader.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace engine::launcher {

namespace {

using Bytes = std::vector<std::uint8_t>;

// A picture in the game's palette; kClear: nothing there.
constexpr int kClear = -1;
struct Picture
{
    int width = 0, height = 0;
    std::vector<std::int16_t> pixels;

    Picture() = default;
    Picture(int w, int h)
        : width(w), height(h),
          pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), kClear)
    {}
    void set(int x, int y, int colour)
    {
        if (x >= 0 && x < width && y >= 0 && y < height)
            pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                   static_cast<std::size_t>(x)] = static_cast<std::int16_t>(colour);
    }
};

int word(const Bytes& b, std::size_t at)
{
    return static_cast<std::int16_t>(b[at] | b[at + 1] << 8);
}

// A patch's size; false if the lump is none.
bool patchSize(const Bytes& patch, int& width, int& height)
{
    if (patch.size() < 8)
        return false;
    width = word(patch, 0);
    height = word(patch, 2);
    return width > 0 && height > 0 && width <= 1024 && height <= 512 &&
           patch.size() >= 8 + static_cast<std::size_t>(width) * 4;
}

// A patch (its columns of posts) into a picture, its left top at x, 0.
// How far below the line's top a patch is drawn (its offset, upside down).
int lowered(const Bytes& patch)
{
    return patch.size() < 8
               ? 0
               : std::clamp(-static_cast<int>(static_cast<std::int16_t>(patch[6] | patch[7] << 8)),
                            0, 12);
}

void addPatch(Picture& to, const Bytes& patch, int x, int y = 0)
{
    int width = 0, height = 0;
    if (!patchSize(patch, width, height))
        return;
    for (int column = 0; column < width; ++column) {
        const std::size_t entry = 8 + static_cast<std::size_t>(column) * 4;
        std::size_t at = patch[entry] | patch[entry + 1] << 8 | patch[entry + 2] << 16 |
                         static_cast<std::size_t>(patch[entry + 3]) << 24;
        while (at + 3 < patch.size() && patch[at] != 0xff) {
            const int top = patch[at], length = patch[at + 1];
            if (at + 3 + static_cast<std::size_t>(length) > patch.size())
                break;
            for (int i = 0; i < length; ++i)
                to.set(x + column, y + top + i, patch[at + 3 + static_cast<std::size_t>(i)]);
            at += 4 + static_cast<std::size_t>(length);
        }
    }
}

Picture pictureOf(const Bytes& lump)
{
    // Raw ones: a classic screen (a title picture), a flat.
    for (const auto& [w, h] : {std::pair{320, 200}, std::pair{64, 64}})
        if (lump.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) {
            Picture raw(w, h);
            std::copy(lump.begin(), lump.end(), raw.pixels.begin());
            return raw;
        }
    int width = 0, height = 0;
    if (!patchSize(lump, width, height))
        return {};
    Picture p(width, height);
    addPatch(p, lump, 0);
    return p;
}

void put32(Bytes& out, std::uint32_t v)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(v >> shift));
}

void putChunk(Bytes& png, const char* type, const Bytes& body)
{
    put32(png, static_cast<std::uint32_t>(body.size()));
    const std::size_t from = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), body.begin(), body.end());
    put32(png,
          static_cast<std::uint32_t>(crc32(0, &png[from], static_cast<uInt>(png.size() - from))));
}

// A PNG of 8 bits a pixel; "nothing there": a colour it does not use, clear.
Bytes pngOf(const Picture& p, const Bytes& playpal)
{
    std::array<bool, 256> used{};
    bool clear = false;
    for (const std::int16_t c : p.pixels) {
        if (c == kClear)
            clear = true;
        else
            used[static_cast<std::size_t>(c)] = true;
    }
    const auto free =
        static_cast<std::size_t>(std::find(used.begin(), used.end(), false) - used.begin());
    const auto none = static_cast<std::uint8_t>(std::min<std::size_t>(free, 255));
    Bytes rows;
    rows.reserve(p.pixels.size() + static_cast<std::size_t>(p.height));
    for (int y = 0; y < p.height; ++y) {
        rows.push_back(0); // (no filter)
        for (int x = 0; x < p.width; ++x) {
            const std::int16_t c =
                p.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(p.width) +
                         static_cast<std::size_t>(x)];
            rows.push_back(c == kClear ? none : static_cast<std::uint8_t>(c));
        }
    }
    uLongf size = compressBound(static_cast<uLong>(rows.size()));
    Bytes packed(size);
    if (compress2(packed.data(), &size, rows.data(), static_cast<uLong>(rows.size()), 1) != Z_OK)
        return {};
    packed.resize(size);

    static const std::uint8_t kMagic[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    Bytes png(kMagic, kMagic + 8);
    Bytes head;
    put32(head, static_cast<std::uint32_t>(p.width));
    put32(head, static_cast<std::uint32_t>(p.height));
    head.insert(head.end(), {8, 3, 0, 0, 0});
    putChunk(png, "IHDR", head);
    putChunk(png, "PLTE", Bytes(playpal.begin(), playpal.begin() + 768));
    if (clear) {
        Bytes alpha(static_cast<std::size_t>(none) + 1, 255);
        alpha.back() = 0;
        putChunk(png, "tRNS", alpha);
    }
    putChunk(png, "IDAT", packed);
    putChunk(png, "IEND", {});
    return png;
}

std::string base64(const Bytes& data)
{
    static const char kDigits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const std::size_t left = data.size() - i;
        const std::uint32_t v = static_cast<std::uint32_t>(data[i]) << 16 |
                                (left > 1 ? static_cast<std::uint32_t>(data[i + 1]) << 8 : 0) |
                                (left > 2 ? data[i + 2] : 0);
        out += kDigits[v >> 18];
        out += kDigits[v >> 12 & 63];
        out += left > 1 ? kDigits[v >> 6 & 63] : '=';
        out += left > 2 ? kDigits[v & 63] : '=';
    }
    return out;
}

// The page's pictures: what it calls each, and the lumps it may be (the
// first there is: not every game has all).
struct Wanted
{
    const char* name;
    std::array<const char*, 3> lumps;
};
constexpr Wanted kWanted[] = {
    {"skull1", {"M_SKULL1", nullptr, nullptr}},  {"skull2", {"M_SKULL2", nullptr, nullptr}},
    {"grin", {"STFEVL0", nullptr, nullptr}},     {"ouch", {"STFOUCH0", nullptr, nullptr}},
    {"kill", {"STFKILL0", nullptr, nullptr}},    {"dead", {"STFDEAD0", nullptr, nullptr}},
    {"percent", {"STTPRCNT", nullptr, nullptr}},
};

std::string fontOf(WadReader& wad, const Bytes& playpal)
{
    constexpr int kLetters = 64, kHigh = 14;
    int high = 1;
    std::vector<Bytes> letters;
    std::string widths;
    int cell = 1;
    bool any = false;
    for (int c = 0; c < kLetters; ++c) {
        char name[9];
        std::snprintf(name, sizeof(name), "STCFN%.3d", c + 33);
        letters.push_back(wad.read(name));
        int width = 0, height = 0;
        const int lower = patchSize(letters.back(), width, height) ? lowered(letters.back()) : 0;
        if (width > 0 && width <= 32) {
            any = true;
            cell = std::max(cell, width);
            high = std::min(std::max(high, height + lower), kHigh);
        } else {
            width = 0;
        }
        widths += (c ? "," : "") + std::to_string(width);
    }
    if (!any)
        return {};
    Picture strip(cell * kLetters, kHigh);
    for (int c = 0; c < kLetters; ++c)
        addPatch(strip, letters[static_cast<std::size_t>(c)], c * cell,
                 lowered(letters[static_cast<std::size_t>(c)]));
    return "\"font\":{\"png\":\"" + base64(pngOf(strip, playpal)) +
           "\",\"high\":" + std::to_string(high + 1) + ",\"cell\":" + std::to_string(cell) +
           ",\"widths\":[" + widths + "]},";
}

} // namespace

std::string UploadArt(const std::string& iwad, const std::string& fontWad)
{
    WadReader wad(iwad);
    const Bytes playpal = wad.read("PLAYPAL");
    if (playpal.size() < 768)
        return "{}";
    // The launcher's font's WAD, in its own colours if it has any: its
    // digits, skull and face too, where it has them.
    WadReader other(fontWad.empty() ? iwad : fontWad);
    const Bytes own = other.read("PLAYPAL");
    const Bytes& otherPal = own.size() < 768 ? playpal : own;
    std::string font = fontOf(other, otherPal);
    if (font.empty())
        font = fontOf(wad, playpal);
    std::string out = "{" + font + "\"pics\":{";
    bool first = true;
    // (All of a set, or none: not two men's faces, nor two kinds of digits.)
    const bool faces =
        other.size("STFST01") > 64 && other.size("STFST41") > 64 && other.size("STFEVL0") > 64;
    const bool digits = other.size("STTNUM0") > 64 && other.size("STTNUM9") > 64;
    const auto add = [&](const std::string& name, const char* lump) {
        const std::string l = lump;
        const bool use = l.compare(0, 3, "STF") == 0   ? faces
                         : l.compare(0, 3, "STT") == 0 ? digits
                                                       : other.size("M_SKULL1") > 64;
        const Bytes theirs = use ? other.read(lump) : Bytes{};
        const Picture p = pictureOf(theirs.empty() ? wad.read(lump) : theirs);
        if (p.pixels.empty())
            return false;
        out += (first ? "\"" : ",\"") + name + "\":\"" +
               base64(pngOf(p, theirs.empty() ? playpal : otherPal)) + "\"";
        first = false;
        return true;
    };
    for (const Wanted& w : kWanted)
        for (const char* lump : w.lumps)
            if (lump && add(w.name, lump))
                break;
    // His face: five states of health, looking right, ahead and left.
    for (char hurt = '0'; hurt <= '4'; ++hurt)
        for (char way = '0'; way <= '2'; ++way)
            add(std::string("st") + hurt + way, (std::string("STFST") + hurt + way).c_str());
    for (char digit = '0'; digit <= '9'; ++digit)
        add(std::string("n") + digit, (std::string("STTNUM") + digit).c_str());
    return out + "}}";
}

} // namespace engine::launcher
