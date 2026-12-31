// SPDX-License-Identifier: GPL-2.0-or-later
//
// The idgames archive (Doom's mods since 1994) as GET MODS sees it: the
// mods checked to play here (checked.h), and a search of all the others (its
// public API, over HTTPS).
//
#pragma once

#include "launcher/games/getmods/picture.h"

#include <cstdint>
#include <functional>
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

// BEST's FILTER: each a choice of its names, 0 the first (all of them).
struct ModFilter
{
    static constexpr const char* kGames[] = {"ANY", "DOOM", "DOOM II"};
    static constexpr const char* kLengths[] = {"ANY", "1 MAP", "2-8 MAPS", "9-20 MAPS", "21+ MAPS"};
    static constexpr const char* kYears[] = {"ANY", "1990S", "2000S", "2010S"};
    static constexpr const char* kShows[] = {"ALL", "NOT HERE YET"};
    static constexpr const char* kSorts[] = {"BEST RATED", "NEWEST", "MOST VOTED", "SMALLEST"};
    // TYPE: what it is (SEARCH's and MY MODS' too).
    static constexpr const char* kTypes[] = {"ANY", "LEVEL PACKS", "GAMEPLAY MODS"};
    int game = 0, length = 0, years = 0, show = 0, sort = 0, type = 0;
    bool all() const
    {
        return game == 0 && length == 0 && years == 0 && show == 0 && sort == 0 && type == 0;
    }
    // Whether TYPE shows one with levels (`pack`) and gameplay changes (`mod`).
    bool shows(bool pack, bool mod) const { return type == 0 || (type == 1 ? pack : mod); }
};
// What an archive's mod is, by its folder: levels/ level packs, misc/
// gameplay mods, combos/ and themes/ either (they are often both).
bool ArchiveHasLevels(const ArchiveMod& mod);
bool ArchiveHasGameplay(const ArchiveMod& mod);
// Those of `mods` (the checked ones) it shows, in its order.
std::vector<ArchiveMod> Filtered(const std::vector<ArchiveMod>& mods, const ModFilter& filter,
                                 const std::function<bool(const ArchiveMod&)>& isHere);

// What to ask kArchiveHost for, to find `words` in a field ("title",
// "author").
std::string SearchTarget(const std::string& words, const char* field);
// Its answer read: DOOM's and DOOM II's mods (a checked one as checked
// knows it), in its order. False: not an answer it should give.
bool ReadSearch(const std::string& answer, const std::vector<ArchiveMod>& checked,
                std::vector<ArchiveMod>& found);

// What the archive has of one mod besides: what its players said, the newest
// first, and its author's text file (a paragraph each). What to ask for, and
// its answer read (false: not an answer it should give).
struct Review
{
    std::string name, text; // (the name mostly "")
    int vote = 0;           // of 5 (0: none)
};
struct ModDetails
{
    std::vector<Review> reviews;
    std::vector<std::string> readme;
};
std::string DetailsTarget(int id);
bool ReadDetails(const std::string& answer, ModDetails& details);
// As kept on the Memory Stick (a line each), and read again.
std::string PackDetails(const ModDetails& details);
bool UnpackDetails(const std::string& text, ModDetails& details);

// A mod's text file, made for 80 columns of one width, as paragraphs to be
// wrapped anew: rules and columns of spaces gone, "Title : ..." each its own.
std::vector<std::string> Paragraphs(const std::string& text);

// The archive's text (HTML, any letters) as plain words the game's font has;
// no e-mail address.
std::string PlainText(const std::string& text, std::size_t most);

} // namespace engine::launcher
