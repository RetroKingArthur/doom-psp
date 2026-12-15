// SPDX-License-Identifier: GPL-2.0-or-later
//
// The idgames archive (Doom's mods since 1994) as GET MODS sees it: the
// mods checked to play here (checked.h), and a search of all the others (its
// public API, over HTTPS).
//
#pragma once

#include "launcher/getmods/picture.h"

#include <cstdint>
#include <string>
#include <vector>

namespace engine::launcher {

struct ArchiveMod
{
    int id = 0;
    std::string title, author, about;
    std::string file; // in the archive: "levels/doom2/megawads/scythe.zip"
    int year = 0;
    double rating = 0; // of 5 (0: none yet)
    int votes = 0;
    std::int64_t size = 0; // the ZIP's, as the archive has it
    // Checked to play (checked.h): the game ("doom", "doom2"), its levels,
    // the ZIP's SHA-1 when it was.
    bool checked = false;
    std::string game;
    int maps = 0;
    std::string sha1;
    PicturePlace picture;

    // Its folder's name in WADS/ ("scythe").
    std::string folder() const;
};

// Where the archive answers, and who has its files (tried in order).
inline constexpr char kArchiveHost[] = "www.doomworld.com";
struct ArchiveMirror
{
    const char* host;
    const char* path; // to the archive's top
};
inline constexpr ArchiveMirror kArchiveMirrors[] = {
    {"ftpmirror1.infania.net", "/pub/idgames/"},
    {"ftp.fu-berlin.de", "/pc/games/idgames/"},
    {"youfailit.net", "/pub/idgames/"},
};

// The checked ones, the best first.
std::vector<ArchiveMod> CheckedMods();

// What to ask kArchiveHost for, to find `words` in titles.
std::string SearchTarget(const std::string& words);
// Its answer read: DOOM's and DOOM II's mods (a checked one as checked
// knows it), in its order. False: not an answer it should give.
bool ReadSearch(const std::string& answer, const std::vector<ArchiveMod>& checked,
                std::vector<ArchiveMod>& found);

// The archive's text (HTML, any letters) as plain words the game's font has;
// no e-mail address.
std::string PlainText(const std::string& text, std::size_t most);

} // namespace engine::launcher
