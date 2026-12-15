// SPDX-License-Identifier: GPL-2.0-or-later
//
// The graphics of ADD MODS' page (page.h): the player's own game's, read
// from its WAD as the page asks for them, so the page looks as that game does
// and none of its artwork comes with ours.
//
#pragma once

#include <string>

namespace engine::launcher {

// The graphics in a WAD the page uses, those it has, as JSON:
//   {"font":{"png":"<base64>","cell":12,"widths":[...]},
//    "pics":{"skull1":"<base64>",...}}
// font: the letters '!' to '`', each at the left of a cell, their widths (0:
// none). Pictures are PNGs with the game's palette. "{}" if it is no game's.
std::string UploadArt(const std::string& iwad);

} // namespace engine::launcher
