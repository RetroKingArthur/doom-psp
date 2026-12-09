// SPDX-License-Identifier: GPL-2.0-or-later
//
// UMAPINFO: per-map settings from UMAPINFO lumps (the 2024 re-release's
// add-ons, SIGIL, the Master Levels and many mods use it): level names,
// the next and secret maps, par times, music, sky, intermission and
// finale pictures and texts, boss actions, and the episode menu. The
// format is the one specified with PrBoom+ (Graf Zahl, 2017); keys this
// engine has no use for (author, kex_...) are read and ignored.
//
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace engine {

// A boss death's line action: when the last thing of `thingType` (an
// mobjtype_t) dies on the map, lines tagged `tag` get `special`.
struct BossAction
{
    int thingType = 0;
    int special = 0;
    int tag = 0;
};

// One map's settings. Unset strings are empty; unset numbers -1.
struct MapInfo
{
    std::string map; // "E1M1" or "MAP01", upper case

    std::string levelName;   // shown on the automap and intermission
    std::string label;       // replaces the "E1M1:" / "level 1:" prefix
    bool labelClear = false; // no prefix at all
    std::string levelPic;    // intermission name graphic
    std::string next;        // the map after it
    std::string nextSecret;  // the map after its secret exit
    std::string skyTexture;
    std::string music;     // lump name
    std::string exitPic;   // intermission background leaving the map
    std::string enterPic;  // and entering the next
    std::string exitAnim;  // ID24 interlevel lumps: the animated backgrounds
    std::string enterAnim; // leaving the map and entering it
    int parTime = -1;      // seconds

    // How the game ends or a story is told after the map (normal exit
    // only). -1 not said, 0 no (overrides a default ending), 1 yes.
    int endGame = -1; // the episode's default end screens
    std::string endPic;
    std::string endFinale; // ID24: a finale lump (a cast call, picture or scroller)
    int endBunny = -1;
    int endCast = -1;
    int noIntermission = -1; // 1: no stats screen before an ending
    std::string interText;   // the story shown after the map (lines joined by \n)
    bool interTextClear = false;
    std::string interTextSecret; // after its secret exit
    bool interTextSecretClear = false;
    std::string interBackdrop; // flat (or graphic) behind the text
    std::string interMusic;

    // Boss actions on the map, replacing the original game's (E1M8...);
    // clear: none at all.
    std::vector<BossAction> bossActions;
    bool bossActionClear = false;
};

// An episode in the New Game menu: its graphic, its name (when there is no
// graphic), its key, and the map it starts on.
struct EpisodeInfo
{
    std::string pic;
    std::string name;
    char key = 0;
    std::string firstMap;
};

// Reads UMAPINFO text into the map table; later definitions of a map
// override earlier ones field by field. Problems go to `errors` as
// "what (line n)".
void G_ParseUmapinfo(const char* text, std::size_t length, std::vector<std::string>& errors);

// Every UMAPINFO lump of the loaded WADs, in load order (I_Printf reports).
void G_LoadUmapinfo();

// The settings of a map, by name ("E5M1", "MAP09"), or null.
const MapInfo* G_MapInfo(const std::string& map);
// The same by the session's numbers.
const MapInfo* G_MapInfo(int episode, int map);

// The episodes UMAPINFO defines, after any "episode = clear"; and whether
// it replaced the original menu's episodes (a clear) or adds to them.
const std::vector<EpisodeInfo>& G_UmapinfoEpisodes();
bool G_UmapinfoEpisodesReplace();

// Whether any UMAPINFO was loaded.
bool G_HaveUmapinfo();

// Map names: "E1M1"/"MAP01" from the session's numbers, and back (false if
// it is not a map name).
std::string G_MapName(int episode, int map);
bool G_ParseMapName(const std::string& name, int& episode, int& map);
// Whether a secret exit leads to the map: a UMAPINFO map's nextsecret, or
// the original games' secret maps.
bool G_IsSecretMap(int episode, int map);

// How leaving a map by its normal exit ends the game, by its UMAPINFO.
enum class MapEnding
{
    Default, // as the original game decides (ExM8, MAP30...)
    None,    // the game goes on (endgame = false and no other end key)
    Game,    // the episode's own end screens (endgame = true)
    Picture, // endpic
    Bunny,   // endbunny
    Cast,    // endcast
    Custom,  // ID24's endfinale lump
};
MapEnding G_MapEnding(const MapInfo* info);

// Forgets everything read (tests).
void G_ClearUmapinfo();

} // namespace engine
