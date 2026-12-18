// SPDX-License-Identifier: GPL-2.0-or-later
//
// The games and mods in the data directory, for the launcher.
//
// Every .wad file there and in its subfolders is identified by its contents
// (its lumps), not its name: the same game ships under different names and
// in different versions (original, Steam/GOG, BFG Edition, Unity port, the
// 2024 re-release), and players copy them where they like. Official games
// and add-ons are recognised and named; any other WAD with maps is a mod,
// placed under the game it was made for. A folder holding mods is one mod:
// all its WADs load together, in name order. The same file copied twice
// (from two releases) is listed once.
//
// Something this engine cannot play yet (it needs DEHACKED, UMAPINFO,
// Boom's map features, or is made for ZDoom-family ports) is still listed,
// with the reason, so players see what they have.
//
#pragma once

#include "core/doomdef.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace engine {

// What a WAD needs beyond the original engine (bit mask).
enum WadNeeds : unsigned
{
    kNeedsNothing = 0,
    kNeedsDehacked = 1u << 0, // (DEHACKED is supported: no longer set)
    kNeedsUmapinfo = 1u << 1, // (UMAPINFO is supported: no longer set)
    kNeedsBoom = 1u << 2,     // (Boom's map features are supported: no longer set)
    kNeedsZdoom = 1u << 3,    // made for ZDoom-family ports (Hexen-format or UDMF maps, scripts)
    kNeedsEpisode5 = 1u << 4, // (episodes past 4 are supported: no longer set)
    kNeedsId24 = 1u << 5,     // the 2024 re-release's engine (Legacy of Rust)
    kNeedsFullGame = 1u << 6, // a mod on the shareware game
    kNeedsBaseGame = 1u << 7, // the game it was made for is not installed
};

// A short reason for the launcher ("NEEDS DEHACKED"), "" for none.
std::string D_DescribeNeeds(unsigned needs);

// What a mod was made for, by its maps' names.
enum class ModFits
{
    Any,   // no maps at all: nothing says which game it was made for
    Doom,  // E1M1... maps: DOOM's games
    Doom2, // MAP01... maps: DOOM II's
};

// A gameplay mod: new weapons, monsters, gore or sounds, but no levels of
// its own (Crispy n Brutal: its one test map past MAP32). Not listed as a
// game: turned on for one, on its GAME DETAILS' MODS page (d_mods).
struct CatalogMod
{
    std::string title;                 // its folder's name, or its file's
    std::string key;                   // identifies it across runs (mods.txt)
    std::vector<std::string> files;    // full paths of its WADs, in load order
    std::vector<std::string> dehFiles; // its folder's .deh/.bex patches
    ModFits fits = ModFits::Any;
    // The games its doompsp.txt names (gameId: "doom2", "tnt"...): only
    // those (empty: as `fits` says).
    std::vector<std::string> games;
    unsigned needs = 0; // WadNeeds (made for GZDoom...): cannot be turned on
    // The game it ran on when mods were games of their own (earlier
    // versions), and its saves' id there: the saves, cache and progress it
    // made are kept for it on that game (none: "").
    std::string home;
    std::string homeSaveId;
};

// A level pack: levels for DOOM's or DOOM II's game (Scythe, Alien
// Vendetta). Not listed as a game: chosen for one, on its GAME DETAILS'
// MAPS page (d_mods). (Without such a game installed: listed under LEVEL
// PACKS, greyed, saying which it needs.)
struct CatalogMaps
{
    std::string title;
    std::string key;                   // identifies it across runs (mods.txt)
    std::string detail;                // "32 MAPS"
    std::vector<std::string> files;    // full paths of its WADs, in load order
    std::vector<std::string> dehFiles; // its folder's .deh/.bex patches
    std::vector<std::string> maps;     // its levels, in order
    ModFits fits = ModFits::Doom2;     // Doom or Doom2
    bool episode4 = false;             // it has E4 maps (not on the registered game)
    // The games it goes on (their keys): those its doompsp.txt names, else
    // those of its kind that have the most of the textures and flats its
    // maps use (all, mostly; a pack made for Plutonia, Plutonia's).
    std::vector<std::string> games;
    // UMAPINFO: its levels are all there are (without it, the game's own
    // ones it does not replace are played too: D_GameWith)
    bool ownOrder = false;
    unsigned needs = 0;    // WadNeeds (made for GZDoom...): cannot be chosen
    bool official = false; // id's (or Romero's SIGIL), not the community's
    // As for CatalogMod: the game it ran on when level packs were games of
    // their own, and its saves' id there.
    std::string home;
    std::string homeSaveId;
};

// One thing the launcher can start.
// A game's release: the DOS games (CLASSIC), the BFG Edition's (BFG), the
// 2024 re-release's (ID24). The names are said wherever editions are.
enum Edition
{
    kEditionClassic,
    kEditionBfg,
    kEditionId24
};
inline constexpr const char* kEditionNames[] = {"CLASSIC", "BFG", "ID24"};

struct CatalogEntry
{
    std::string title;                 // "DOOM II: HELL ON EARTH", "NO REST FOR THE LIVING"
    std::string version;               // its edition's name: when installed from several
                                       // releases (its versions are listed together)
    std::string detail;                // version or what it runs on (GAME DETAILS' ABOUT)
    std::string iwad;                  // full path of the game it runs on
    std::vector<std::string> files;    // full paths of the WADs loaded over it, in order
    std::vector<std::string> dehFiles; // full paths of .deh/.bex patches applied after
    GameMode_t mode = indetermined;
    GameMission_t mission = none;
    int edition = kEditionClassic; // its release (Edition)
    bool french = false;
    // Its IWAD is Freedoom's (FreeDM, Phase 1 or 2), not one of id's.
    bool freedoom = false;
    std::string saveId;   // keeps its saves apart from other entries'
    int firstEpisode = 1; // where a new game starts (the Master Levels'
    int firstMap = 1;     // maps are spread over the slots)
    unsigned needs = 0;   // WadNeeds: playable when 0
    std::string key;      // identifies it across runs (remembered choice)
    // Its levels, in order (E1M1..., MAP01...): its add-on's own, else its
    // game's (GAME DETAILS' PROGRESS).
    std::vector<std::string> maps;
    // Which game it is, or (an add-on) runs on: "doom" (DOOM, Ultimate
    // DOOM), "doom2", "tnt", "plutonia", "freedoom1", "freedoom2", "freedm":
    // the names a mod's doompsp.txt uses.
    std::string gameId;
    // A game level packs go on (DOOM's, DOOM II's or Final DOOM's: not
    // FreeDM, an add-on or the shareware game).
    bool takesMaps = false;
    // The level pack played (key empty: none) and the gameplay mods on top,
    // in load order (d_mods: D_GameWith). `files`, `dehFiles` and `maps`
    // are then the pack's.
    CatalogMaps levelPack;
    std::vector<CatalogMod> mods;
    // One of the player's own (the launcher's MY GAMES): a game, its pack
    // and mods under the name given, said alone.
    bool named = false;
};

struct CatalogGroup
{
    std::string title; // "DOOM II", "LEVEL PACKS"
    std::vector<CatalogEntry> entries;
};

// Scans the data directory (and four levels of subfolders). Groups
// with no entries are left out. progress: after each file looked at, told
// how many of how many (the launcher's loading screen).
using CatalogProgress = std::function<void(int done, int total)>;
struct Catalog
{
    std::vector<CatalogGroup> groups;
    std::vector<CatalogMaps> maps; // the level packs, by title
    std::vector<CatalogMod> mods;  // the gameplay mods, by title
};
Catalog D_BuildCatalog(const CatalogProgress& progress = {});

// Map names (E1M1, MAP01...) in the order a game plays them, each once.
std::vector<std::string> D_LevelsInOrder(std::vector<std::string> maps);

// A save directory's id for a name and a key (at most 12 characters,
// letters and digits): the name's first letters, a hash of the key.
std::string D_SaveIdFor(const std::string& name, const std::string& key);

// What a game is made of, as one number: the WADs in load order (each
// one's lump directory: names and sizes; a file that is no WAD, its name
// and size) and the patches' text. Consoles play together only when it
// matches; the launcher finds the entry for a game a host announces by it.
// Files already read are remembered (by path).
std::uint32_t D_FilesFingerprint(const std::vector<std::string>& wads,
                                 const std::vector<std::string>& patches);
// An entry's (its IWAD, its WADs, its patches; then its mods', each's WADs
// and patches in their order: as the game loads them).
std::uint32_t D_EntryFingerprint(const CatalogEntry& entry);
// One WAD's part of a fingerprint (read once, then remembered), and one
// known already (the launcher's scan.cache: no file read again).
std::uint32_t D_WadFingerprint(const std::string& path);
void D_KnowWadFingerprint(const std::string& path, std::uint32_t fingerprint);
// None remembered: files changed while the launcher ran.
void D_ForgetFingerprints();

// What one WAD file contains, as far as the catalogue cares (exposed for
// tests).
struct WadScan
{
    std::string path;
    bool valid = false;
    bool iwad = false;
    std::vector<std::string> maps; // map marker lumps: E1M1 / MAP01 forms
    bool doomData = false;         // has STBAR and PLAYPAL (a Doom game, not Heretic/Hexen/...)
    bool freedoom = false, freedm = false;
    bool bfg = false;       // DMENUPIC: the BFG Edition's (and later) IWADs
    bool rerelease = false; // GAMECONF: the 2024 re-release's
    std::uint32_t directoryOffset = 0, lumpCount = 0; // with the name: the same file
    bool tnt = false, plutonia = false;
    bool dehacked = false, umapinfo = false, zdoom = false;
    // A DECORATE lump: new actors for ZDoom-family ports; with a DEHACKED
    // patch beside it, an extra for them (the patch is the mod).
    bool decorate = false;
    // The textures and flats it has, and (maps) those its maps use that it
    // has not (sorted).
    std::vector<std::string> textures, wanted;
};
WadScan D_ScanWad(const std::string& path);
// What tells a file from another without opening it: its size and when it
// last changed ("" if the platform cannot say). Caches key on it.
std::string D_FileIdentity(const std::string& path);
// The same, as the catalogue's last listing of the data directory told it
// (no call to the platform: a WAD's size and time come with the listing);
// D_FileIdentity's for a file it did not list.
std::string D_ListedIdentity(const std::string& path);
// The last D_BuildCatalog's WADs, and how many of them it read (the rest:
// unchanged, from catalog.cache).
struct CatalogCacheUse
{
    int wads = 0, read = 0;
};
CatalogCacheUse D_CatalogCacheUse();

} // namespace engine
