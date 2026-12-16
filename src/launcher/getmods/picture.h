// SPDX-License-Identifier: GPL-2.0-or-later
//
// A mod's picture (its title screen, TITLEPIC), small: out of its WAD here,
// or out of the beginning of its ZIP as it arrives; kept on the Memory Stick
// once made.
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

// The shape of Doom's screen (320 x 200), halved.
struct ModPicture
{
    static constexpr int kWidth = 160, kHeight = 100;
    std::vector<std::uint16_t> pixels; // kWidth x kHeight, 5-6-5 (red low); empty: none
    bool empty() const { return pixels.empty(); }
};

// Where a checked mod's ZIP has its title picture (tools/modlist.py).
struct PicturePlace
{
    std::uint32_t entry = 0;   // the WAD's own header in the ZIP
    std::uint32_t bytes = 0;   // from there on, to fetch (0: no picture)
    std::uint32_t at = 0;      // in the WAD: the picture,
    std::uint32_t size = 0;    //
    std::int64_t palette = -1; // and its own palette (-1: the game's)
};

// A title picture (a patch, or a raw 320 x 200 one) made small. Nothing a
// stranger's file holds is trusted. Empty if it is neither.
ModPicture MakePicture(const std::vector<std::uint8_t>& lump,
                       const std::vector<std::uint8_t>& playpal);

// The picture of WADs here (their paths, as the game loads them: the last
// with one counts), or empty.
ModPicture PictureOf(const std::vector<std::string>& wads,
                     const std::vector<std::uint8_t>& playpal);

// The picture and palette out of a ZIP, from its WAD's header on.
class PictureStream
{
public:
    PictureStream(const PicturePlace& place, std::vector<std::uint8_t> playpal);
    ~PictureStream();
    PictureStream(const PictureStream&) = delete;
    PictureStream& operator=(const PictureStream&) = delete;

    // false: it is not what it should be.
    bool take(const char* data, std::size_t size);
    ModPicture picture() const; // (empty: not all of it came)

private:
    struct Inflater;
    bool unpacked(const std::uint8_t* data, std::size_t size);

    PicturePlace place_;
    std::vector<std::uint8_t> playpal_, lump_, head_;
    std::unique_ptr<Inflater> inflater_;
    std::size_t skip_ = 0; // of the header's name and extras
    bool headDone_ = false, stored_ = false, ended_ = false;
    std::uint64_t at_ = 0; // in the WAD
    std::size_t lumpGot_ = 0, paletteGot_ = 0;
};

// Kept ones (PICTURES/<name>.pic in the save directory).
bool ReadKeptPicture(const std::string& name, ModPicture& picture);
void KeepPicture(const std::string& name, const ModPicture& picture);
bool HasKeptPicture(const std::string& name);
void ForgetPicture(const std::string& name);

} // namespace engine::launcher
