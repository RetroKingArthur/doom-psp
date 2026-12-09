// SPDX-License-Identifier: GPL-2.0-or-later
//
// Players' icons: a picture each player chooses (a PNG in icons/, the
// launcher's SETTINGS: MULTIPLAYER), shown for them on the intermission
// in place of their colour's marine head (STPB0-3, 35x33). Each console
// converts its own to the game's palette and sends it to the others
// (net/net_extras); nothing here reads the WAD or the network.
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace engine {

// The intermission's player pictures' size: an icon is fitted into it.
constexpr int kIconWidth = 35;
constexpr int kIconHeight = 33;

struct PlayerIcon
{
    int width = 0; // kIconWidth x kIconHeight when made (empty: none)
    int height = 0;
    std::vector<std::uint8_t> pixels; // palette indexes, row by row
    std::vector<std::uint8_t> opaque; // 1 where a pixel is drawn
};

// A PNG fitted into the icon's size (its aspect kept, centred; smaller
// pictures grow, larger shrink, each pixel the average it covers), in the
// game's palette (`playpal`, 768 bytes): alpha under half is transparent.
// False if the data is not a PNG M_DecodePng reads.
bool D_IconFromPng(const std::uint8_t* png, std::size_t size, const std::uint8_t* playpal,
                   PlayerIcon& icon);

// For the network: width, height, a bit a pixel (drawn or not), then the
// drawn pixels' indexes. Unpack checks it all (false: not an icon).
std::vector<std::uint8_t> D_PackIcon(const PlayerIcon& icon);
bool D_UnpackIcon(const std::uint8_t* data, std::size_t size, PlayerIcon& icon);

// As a Doom picture (patch_t: columns of posts), offsets 0, for V_DrawPatch
// where STPBn is drawn.
std::vector<std::uint8_t> D_IconPatch(const PlayerIcon& icon);

} // namespace engine
