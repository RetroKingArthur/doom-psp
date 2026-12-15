// SPDX-License-Identifier: GPL-2.0-or-later
//
// Reading lumps from a WAD file, for the launcher: it runs before the game
// has loaded any (w_wad), so it reads what it shows straight from the files.
//
#pragma once

#include "platform/Platform.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

class WadReader
{
public:
    explicit WadReader(const std::string& path);

    // What tells this file from another without reading it: its size and
    // header (lump count, directory offset); "" if it cannot be read.
    static std::string identity(const std::string& path);

    // Its songs (D_...) as one number: their names and sizes (the same
    // songs in two WADs, the same number); 0 if none.
    std::uint32_t musicHash() const;

    // Its font (STCFN033...) as one number: the letters themselves; 0 if
    // it has none.
    std::uint32_t fontHash();

    // The names of its lumps starting with `prefix` (upper case), each once,
    // in the WAD's order.
    std::vector<std::string> names(const char* prefix) const;

    // That lump's size (0: none).
    std::size_t size(const char* name) const;

    // The last lump of that name (as W_GetNumForName finds it), or empty.
    std::vector<std::uint8_t> read(const char* name);

private:
    std::unique_ptr<platform::File> file_;
    std::vector<unsigned char> directory_;
};

} // namespace engine::launcher
