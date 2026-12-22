// SPDX-License-Identifier: GPL-2.0-or-later
//
// The games and mods in the data directory: see d_catalog.h.
//
#include "game/d_catalog.h"
#include "core/per_game.h"


#include "platform/Platform.h"

#include <algorithm>
#include <iterator>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <strings.h>

namespace engine {

namespace {

std::uint32_t readLE32(const unsigned char* p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}

std::string upper(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// A game's levels in their order (E1M1... by episode, MAP01... by number),
// each once.
std::vector<std::string> levelsInOrder(std::vector<std::string> maps)
{
    auto order = [](const std::string& m) {
        if (m.size() >= 4 && (m[0] == 'E' || m[0] == 'e') && (m[2] == 'M' || m[2] == 'm'))
            return std::make_pair(m[1] - '0', std::strtol(m.c_str() + 3, nullptr, 10));
        return std::make_pair(0, std::strtol(m.c_str() + 3, nullptr, 10));
    };
    for (std::string& m : maps)
        for (char& c : m)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    std::sort(maps.begin(), maps.end(),
              [&order](const std::string& a, const std::string& b) { return order(a) < order(b); });
    maps.erase(std::unique(maps.begin(), maps.end()), maps.end());
    return maps;
}

std::string lower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool endsWith(const std::string& s, const char* suffix)
{
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && strcasecmp(s.c_str() + s.size() - n, suffix) == 0;
}

std::string baseName(const std::string& path)
{
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string stem(const std::string& path)
{
    std::string name = baseName(path);
    const std::size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

// E1M1..E9M9 and MAP01..MAP99 marker names.
bool isMapName(const char* n)
{
    if (n[0] == 'E' && std::isdigit(static_cast<unsigned char>(n[1])) && n[2] == 'M' &&
        std::isdigit(static_cast<unsigned char>(n[3])) && n[4] == '\0')
        return true;
    return std::strncmp(n, "MAP", 3) == 0 && std::isdigit(static_cast<unsigned char>(n[3])) &&
           std::isdigit(static_cast<unsigned char>(n[4])) && n[5] == '\0';
}

bool hasMap(const WadScan& w, const char* name)
{
    return std::find(w.maps.begin(), w.maps.end(), name) != w.maps.end();
}

bool hasEpisodeMaps(const WadScan& w, char episode)
{
    return std::any_of(w.maps.begin(), w.maps.end(), [episode](const std::string& m) {
        return m.size() == 4 && m[0] == 'E' && m[1] == episode;
    });
}

bool doom2Maps(const WadScan& w)
{
    return std::any_of(w.maps.begin(), w.maps.end(),
                       [](const std::string& m) { return m.size() == 5; });
}

// For the save directory names (at most 12 characters, letters and digits):
// the name's first letters and a hash of the whole key.
std::string saveIdFor(const std::string& name, const std::string& key)
{
    std::string id;
    for (char c : upper(name))
        if (std::isalnum(static_cast<unsigned char>(c)) && id.size() < 8)
            id.push_back(c);
    std::uint32_t h = 2166136261u; // FNV-1a
    for (char c : key)
        h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    char hex[8];
    std::snprintf(hex, sizeof(hex), "%04X", static_cast<unsigned>(h & 0xffff));
    return id + hex;
}

// ---------------------------------------------------------------------------
// Official add-ons, by file name (their lumps are ordinary maps)
// ---------------------------------------------------------------------------

struct MasterLevel
{
    const char* file;
    const char* title;
};

// Master Levels for DOOM II (1995): one map each, in various slots.
constexpr MasterLevel kMasterLevels[] = {
    {"attack.wad", "ATTACK"},
    {"blacktwr.wad", "BLACK TOWER"},
    {"bloodsea.wad", "BLOODSEA KEEP"},
    {"canyon.wad", "CANYON"},
    {"catwalk.wad", "THE CATWALK"},
    {"combine.wad", "THE COMBINE"},
    {"fistula.wad", "THE FISTULA"},
    {"garrison.wad", "THE GARRISON"},
    {"geryon.wad", "GERYON"},
    {"manor.wad", "TITAN MANOR"},
    {"mephisto.wad", "MEPHISTO'S MAUSOLEUM"},
    {"minos.wad", "MINOS' JUDGEMENT"},
    {"nessus.wad", "NESSUS"},
    {"paradox.wad", "PARADOX"},
    {"subspace.wad", "SUBSPACE"},
    {"subterra.wad", "SUBTERRA"},
    {"teeth.wad", "THE EXPRESS ELEVATOR TO HELL"},
    {"ttrap.wad", "TRAPPED ON TITAN"},
    {"vesperas.wad", "VESPERAS"},
    {"virgil.wad", "VIRGIL'S LEAD"},
};

const MasterLevel* masterLevel(const std::string& file)
{
    for (const MasterLevel& m : kMasterLevels)
        if (strcasecmp(m.file, file.c_str()) == 0)
            return &m;
    return nullptr;
}

// Files that come with official releases but are not games or add-ons on
// their own: the 2024 re-release's extras and Legacy of Rust's resources,
// Sigil's MP3 soundtrack.
bool isSupportFile(const std::string& file)
{
    const std::string f = lower(file);
    return f == "extras.wad" || f == "id24res.wad" || f.rfind("id1-", 0) == 0 ||
           f.find("shreds") != std::string::npos;
}

// Official add-ons recognised by name (addAddOn).
bool isOfficialAddOn(const std::string& file)
{
    return masterLevel(file) || file == "nerve.wad" || file == "masterlevels.wad" ||
           file == "id1.wad" || file == "iddm1.wad" || file.rfind("sigil", 0) == 0;
}

// ---------------------------------------------------------------------------
// Building the catalogue
// ---------------------------------------------------------------------------

enum class Family
{
    None,
    Doom,
    Doom2
};

struct Found
{
    WadScan scan;
    std::string rel;    // path relative to the data directory
    std::string folder; // first-level subfolder ("" at the top)
};

struct Game
{
    CatalogEntry entry;
    Family family = Family::None;
    int preference = 0; // higher: chosen first as the base of add-ons
    bool freedoom = false;
};

const char* familyName(Family f)
{
    return f == Family::Doom ? "DOOM" : f == Family::Doom2 ? "DOOM II" : "";
}

CatalogCacheUse g_cacheUse; // the last build's
// The last listing's files (whole paths): their identities.
std::map<std::string, std::string> g_listed;

std::string identityOf(std::int64_t size, std::int64_t time)
{
    if (size < 0 || time == 0)
        return {};
    return std::to_string(size) + ":" + std::to_string(time);
}

class Builder
{
public:
    explicit Builder(CatalogProgress progress) : progress_(std::move(progress)) { readKept(); }

    Catalog build()
    {
        collect();
        for (const Found& f : found_)
            if (f.scan.iwad && f.scan.doomData && !f.scan.maps.empty())
                addGame(f);
        // Other IWADs (Heretic, Hexen, Strife...) are not Doom games.
        // (A WAD without maps at the top: a gameplay mod, as addMod sees.)
        for (const Found& f : found_)
            if (!f.scan.iwad && (!f.scan.maps.empty() || (f.folder.empty() && f.scan.lumpCount)))
                addAddOn(f);
        addFolderMods();
        nameUltimate();
        nameVersions();

        Catalog catalog;
        for (const char* title : {"DOOM", "DOOM II", "FINAL DOOM", "FREEDOOM", "LEVEL PACKS"}) {
            auto it = groups_.find(title);
            if (it != groups_.end() && !it->second.empty())
                catalog.groups.push_back({title, it->second});
        }
        std::sort(maps_.begin(), maps_.end(),
                  [](const CatalogMaps& a, const CatalogMaps& b) { return a.title < b.title; });
        std::sort(mods_.begin(), mods_.end(),
                  [](const CatalogMod& a, const CatalogMod& b) { return a.title < b.title; });
        catalog.maps = std::move(maps_);
        catalog.mods = std::move(mods_);
        return catalog;
    }

private:
    // DOOM with its fourth episode is listed as DOOM, unless the three-episode
    // DOOM is installed too: then it is THE ULTIMATE DOOM (two games, not
    // editions of one).
    void nameUltimate()
    {
        auto doom = groups_.find("DOOM");
        if (doom == groups_.end())
            return;
        std::vector<CatalogEntry>& entries = doom->second;
        const bool older = std::any_of(entries.begin(), entries.end(), [&](const CatalogEntry& e) {
            return versions_.count(e.key) && e.mode == registered;
        });
        if (older)
            for (CatalogEntry& e : entries)
                if (versions_.count(e.key) && e.mode == retail)
                    e.title = "THE ULTIMATE DOOM";
    }

    // The same game from several releases (the 2024 re-release ships the
    // DOS versions too): its versions are named and listed together, the
    // original first.
    void nameVersions()
    {
        for (auto& [group, entries] : groups_) {
            // The games (not add-ons): each title's versions together, where
            // its first one was, the original first.
            std::vector<std::size_t> slots;
            std::map<std::string, std::size_t> firstOf;
            std::map<std::string, int> copies;
            for (std::size_t i = 0; i < entries.size(); ++i)
                if (versions_.count(entries[i].key)) {
                    slots.push_back(i);
                    firstOf.emplace(entries[i].title, i);
                    ++copies[entries[i].title];
                }
            std::vector<CatalogEntry> games;
            games.reserve(slots.size());
            for (std::size_t i : slots)
                games.push_back(entries[i]);
            std::stable_sort(games.begin(), games.end(),
                             [&](const CatalogEntry& a, const CatalogEntry& b) {
                                 if (a.title != b.title)
                                     return firstOf[a.title] < firstOf[b.title];
                                 return versions_[a.key] < versions_[b.key];
                             });
            for (std::size_t k = 0; k < slots.size(); ++k) {
                if (copies[games[k].title] > 1)
                    games[k].version = kEditionNames[games[k].edition];
                entries[slots[k]] = std::move(games[k]);
            }
        }
    }


    // The data directory and four levels of folders below it (as releases
    // unpack: rerelease/dosdoom/base/doom2/DOOM2.WAD).
    void collect()
    {
        // The files listed first (quick: no file read), then each read, so
        // progress can tell how many of how many.
        g_listed.clear();
        walk("", 0);
        for (std::size_t i = 0; i < files_.size(); ++i) {
            consider(files_[i].first, files_[i].second);
            if (progress_)
                progress_(static_cast<int>(i + 1), static_cast<int>(files_.size()));
        }
        g_cacheUse = {wads_, read_};
        // The WADs' scans kept for the next start (those gone: forgotten).
        if (keptChanged_ || kept_.size() != used_)
            writeKept();
        std::sort(found_.begin(), found_.end(),
                  [](const Found& a, const Found& b) { return lower(a.rel) < lower(b.rel); });
    }

    void walk(const std::string& folder, int depth)
    {
        auto& fs = platform::fileSystem();
        for (const auto& entry : fs.listWithSizes(fs.dataDirectory() + folder)) {
            const std::string& name = entry.name;
            std::string rel = folder;
            rel += name;
            if (name.back() != '/') {
                g_listed[fs.dataDirectory() + rel] = identityOf(entry.size, entry.modified);
                files_.emplace_back(rel, folder);
            } else if (depth < 4) {
                walk(rel, depth + 1);
            }
        }
    }

    void consider(const std::string& rel, const std::string& folder)
    {
        if (rel.back() == '/')
            return;
        if (lower(baseName(rel)) == "doompsp.txt") {
            infoFiles_[folder] = platform::fileSystem().dataDirectory() + rel;
            return;
        }
        if (endsWith(rel, ".deh") || endsWith(rel, ".bex")) {
            dehFiles_[folder].push_back(platform::fileSystem().dataDirectory() + rel);
            return;
        }
        if (lower(baseName(rel)) == "id24res.wad") {
            // ID24's shared resources (Legacy of Rust's weapon and fuel
            // pickups, the incinerator's sound), loaded with id1.wad.
            id24res_[rel.substr(0, rel.rfind('/') + 1)] =
                platform::fileSystem().dataDirectory() + rel;
            return;
        }
        if (!endsWith(rel, ".wad") || isSupportFile(baseName(rel)))
            return;
        WadScan scan = scanOf(rel);
        if (!scan.valid)
            return;
        // The BFG Edition's games are PWADs by their header: games all the
        // same (a scan kept from before this was known, too).
        if (scan.bfg && scan.doomData)
            scan.iwad = true;
        // The same file from another release (the 2024 re-release ships the
        // DOS versions too): once is enough.
        for (const Found& f : found_)
            if (strcasecmp(baseName(f.rel).c_str(), baseName(rel).c_str()) == 0 &&
                f.scan.directoryOffset == scan.directoryOffset &&
                f.scan.lumpCount == scan.lumpCount)
                return;
        found_.push_back({std::move(scan), rel, folder});
    }

    // A game's release and what it holds, in a line ("ID24: 4 EPISODES, 36
    // MAPS"): GAME DETAILS' ABOUT.
    static std::string describeGame(const WadScan& w, const CatalogEntry& e)
    {
        std::string text =
            e.edition == kEditionClassic ? "" : std::string(kEditionNames[e.edition]) + ": ";
        const auto maps = static_cast<int>(w.maps.size());
        const std::string mapCount = std::to_string(maps) + (maps == 1 ? " MAP" : " MAPS");
        if (e.mode == shareware)
            return text + "SHAREWARE, " + mapCount;
        if (e.mode == commercial)
            return text + (w.freedm ? std::to_string(maps) + " DEATHMATCH MAPS" : mapCount);
        int episodes = 0;
        for (char episode = '1'; episode <= '9'; ++episode)
            episodes += hasEpisodeMaps(w, episode) ? 1 : 0;
        return text + std::to_string(episodes) + (episodes == 1 ? " EPISODE, " : " EPISODES, ") +
               mapCount;
    }

    void addGame(const Found& f)
    {
        const WadScan& w = f.scan;
        Game g;
        CatalogEntry& e = g.entry;
        e.iwad = w.path;
        e.maps = levelsInOrder(w.maps);
        e.key = "game:" + lower(f.rel);
        const std::string file = lower(baseName(f.rel));
        std::string group;
        e.freedoom = w.freedoom || w.freedm;
        if (w.freedm) {
            e.title = "FREEDM";
            e.mode = commercial;
            e.mission = doom2;
            e.saveId = "FREEDM";
            group = "FREEDOOM";
        } else if (w.freedoom && doom2Maps(w)) {
            // Saves keep the names they had before games were kept apart.
            e.title = "FREEDOOM: PHASE 2";
            e.mode = commercial;
            e.mission = doom2;
            e.saveId = "";
            g.family = Family::Doom2;
            g.preference = 1;
            g.freedoom = true;
            group = "FREEDOOM";
        } else if (w.freedoom) {
            e.title = "FREEDOOM: PHASE 1";
            e.mode = retail;
            e.mission = doom;
            e.saveId = "FREEDOOM1";
            g.family = Family::Doom;
            g.preference = 1;
            g.freedoom = true;
            group = "FREEDOOM";
        } else if (doom2Maps(w)) {
            e.mode = commercial;
            if (w.tnt || file == "tnt.wad") {
                e.title = "TNT: EVILUTION";
                e.mission = pack_tnt;
                e.saveId = "TNT";
                group = "FINAL DOOM";
            } else if (w.plutonia || file == "plutonia.wad") {
                e.title = "THE PLUTONIA EXPERIMENT";
                e.mission = pack_plut;
                e.saveId = "PLUTONIA";
                group = "FINAL DOOM";
            } else if (file == "doom2f.wad") {
                e.title = "DOOM II (FRENCH)";
                e.mission = doom2;
                e.french = true;
                e.saveId = "DOOM2F";
                group = "DOOM II";
                g.family = Family::Doom2;
                g.preference = 2;
            } else {
                e.title = "DOOM II: HELL ON EARTH";
                e.mission = doom2;
                e.saveId = "DOOM2";
                group = "DOOM II";
                g.family = Family::Doom2;
                g.preference = 3;
            }
        } else {
            e.mission = doom;
            e.saveId = "DOOM";
            group = "DOOM";
            if (hasMap(w, "E4M1")) {
                e.title = "DOOM"; // (THE ULTIMATE DOOM beside the older one: nameUltimate)
                e.mode = retail;
                g.family = Family::Doom;
                g.preference = 4;
            } else if (hasMap(w, "E2M1")) {
                e.title = "DOOM";
                e.mode = registered;
                g.family = Family::Doom;
                g.preference = 3;
            } else {
                e.title = "DOOM SHAREWARE";
                e.mode = shareware;
                e.saveId = "DOOM1";
                g.family = Family::Doom;
                g.preference = 0; // mods need the full game
            }
        }
        e.edition = w.rerelease ? kEditionId24 : w.bfg ? kEditionBfg : kEditionClassic;
        e.detail = describeGame(w, e);
        e.gameId = w.freedm                 ? "freedm"
                   : w.freedoom             ? (e.mode == commercial ? "freedoom2" : "freedoom1")
                   : e.mission == pack_tnt  ? "tnt"
                   : e.mission == pack_plut ? "plutonia"
                   : e.mode == commercial   ? "doom2"
                                            : "doom";
        e.takesMaps = !w.freedm && e.mode != shareware;
        gameTextures_[e.key] = std::set<std::string>(w.textures.begin(), w.textures.end());
        versions_[e.key] = e.edition;
        // Each release's saves apart from the others' (their WADs differ);
        // the original keeps the plain id.
        if (!e.saveId.empty() && (w.rerelease || w.bfg))
            e.saveId += w.rerelease ? "KEX" : "BFG";
        games_.push_back(g);
        groups_[group].push_back(e);
    }

    // The installed game add-ons for `family` run on: the real game before
    // Freedoom, the fullest version first. Null if there is none.
    const Game* baseFor(Family family, bool needsEpisode4) const
    {
        const Game* best = nullptr;
        for (const Game& g : games_) {
            if (g.family != family)
                continue;
            if (needsEpisode4 && g.entry.mode == registered)
                continue;
            if (!best || g.preference > best->preference)
                best = &g;
        }
        return best;
    }

    // An add-on entry on the best base for `family`.
    CatalogEntry onBase(Family family, bool needsEpisode4, std::vector<std::string> files,
                        std::string title, std::string key, const std::vector<std::string>& maps)
    {
        CatalogEntry e;
        e.maps = levelsInOrder(maps);
        e.title = std::move(title);
        e.files = std::move(files);
        e.key = std::move(key);
        const Game* base = baseFor(family, needsEpisode4);
        if (!base) {
            e.needs |= kNeedsBaseGame;
            e.detail = std::string("NEEDS ") + familyName(family);
            return e;
        }
        e.iwad = base->entry.iwad;
        e.gameId = base->entry.gameId;
        e.mode = base->entry.mode;
        e.mission = base->entry.mission;
        e.french = base->entry.french;
        e.freedoom = base->entry.freedoom;
        if (base->entry.mode == shareware)
            e.needs |= kNeedsFullGame;
        e.detail = (base->freedoom ? "ON " : "FOR ") + base->entry.title;
        return e;
    }

    static unsigned needsOf(const WadScan& w)
    {
        // DEHACKED, UMAPINFO (d_deh, g_mapinfo) and Boom's map features
        // (p_boom, p_genlin, p_scroll, r_boom) are supported.
        unsigned needs = 0;
        if (w.zdoom || (w.decorate && !w.dehacked))
            needs |= kNeedsZdoom;
        return needs;
    }

    static Family familyOf(const WadScan& w) { return doom2Maps(w) ? Family::Doom2 : Family::Doom; }

    void addAddOn(const Found& f)
    {
        const WadScan& w = f.scan;
        const std::string file = lower(baseName(f.rel));
        const std::string key = "addon:" + lower(f.rel);

        if (const MasterLevel* ml = masterLevel(file)) {
            addOfficialPack(f, {w.path}, ml->title, saveIdFor("ML" + stem(file), key),
                            Family::Doom2, w.umapinfo);
            return;
        }
        if (file == "nerve.wad") {
            addOfficialPack(f, {w.path}, "NO REST FOR THE LIVING", "NERVE", Family::Doom2);
            return;
        }
        if (file == "masterlevels.wad") {
            addOfficialPack(f, {w.path}, "MASTER LEVELS (ALL)", "MASTERLVL", Family::Doom2,
                            w.umapinfo);
            return;
        }
        if (file == "iddm1.wad") {
            // MBF21 maps with its own things (one map's missing flat is
            // drawn with another): arenas for deathmatch, on DOOM II's MAPS.
            addOfficialPack(f, {w.path}, "ID DEATHMATCH PACK", "IDDM1", Family::Doom2, true,
                            "DEATHMATCH MAPS");
            return;
        }
        if (file == "id1.wad") {
            // With ID24's resources from its folder, loaded first (id1.wad's
            // own lumps take precedence).
            std::vector<std::string> files{w.path};
            const auto res = id24res_.find(f.rel.substr(0, f.rel.rfind('/') + 1));
            if (res != id24res_.end())
                files.insert(files.begin(), res->second);
            addOfficialPack(f, files, "LEGACY OF RUST", "ID1", Family::Doom2);
            return;
        }
        if (file.rfind("sigil", 0) == 0) {
            const bool second = file.find("ii") != std::string::npos || file.find("sigil2") == 0;
            const bool compat =
                hasEpisodeMaps(w, '3') && !hasEpisodeMaps(w, '5') && !hasEpisodeMaps(w, '6');
            std::string title = second ? "SIGIL II" : "SIGIL";
            if (compat)
                title += " (AS EPISODE 3)";
            // (As episode 3: a new game at E3M1, its first map.)
            addOfficialPack(f, {w.path}, title, saveIdFor(second ? "SIGIL2" : "SIGIL", key),
                            Family::Doom);
            return;
        }
        if (!f.folder.empty())
            return; // part of a folder mod (addFolderMods)
        addMod({&f}, upper(stem(file)), key);
    }

    // A subfolder's mods load together as one.
    void addFolderMods()
    {
        // (A folder holding a game, as a release unpacks, is no mod: its
        // other WADs are the release's own extras.)
        std::set<std::string> games;
        for (const Found& f : found_)
            if (f.scan.iwad)
                games.insert(f.folder);
        std::map<std::string, std::vector<const Found*>> folders;
        for (const Found& f : found_) {
            if (f.folder.empty() || f.scan.iwad)
                continue;
            if (isOfficialAddOn(lower(baseName(f.rel))))
                continue;
            folders[f.folder].push_back(&f);
        }
        for (auto& [folder, files] : folders) {
            const bool anyMaps = std::any_of(files.begin(), files.end(),
                                             [](const Found* f) { return !f->scan.maps.empty(); });
            if (!anyMaps && games.count(folder))
                continue; // (maps: a mod for the game beside it, as before)
            // Named after the folder holding it (its last part).
            std::string title = upper(baseName(folder.substr(0, folder.size() - 1)));
            // Loaded in name order, the WADs with maps first: the map sets,
            // then what goes on top of them (a gameplay mod's add-ons, as
            // Crispy and Brutal's weapons, after the mod they change).
            std::stable_partition(files.begin(), files.end(),
                                  [](const Found* f) { return !f->scan.maps.empty(); });
            addMod(files, title, "mod:" + lower(folder), infoOf(folder));
        }
    }

    // A mod folder's doompsp.txt: what its author says it is.
    //   title = MY MOD              (shown instead of the folder's name)
    //   kind = mod                  (a gameplay mod; maps: a level pack)
    //   games = doom2, tnt, plutonia (doom, doom2, tnt, plutonia, freedoom1,
    //                                freedoom2, freedm: only those)
    // Lines of other names, and # comments, are left alone.
    struct ModInfo
    {
        std::string title, kind;
        std::vector<std::string> games;
    };

    ModInfo infoOf(const std::string& folder) const
    {
        ModInfo info;
        const auto found = infoFiles_.find(folder);
        if (found == infoFiles_.end())
            return info;
        auto file = platform::fileSystem().open(found->second, platform::File::Mode::Read);
        if (!file || file->size() > 16384)
            return info;
        std::string text(static_cast<std::size_t>(file->size()), '\0');
        if (!file->readExact(text.data(), text.size()))
            return info;
        auto trim = [](const std::string& t) {
            const std::size_t a = t.find_first_not_of(" \t\r");
            const std::size_t b = t.find_last_not_of(" \t\r");
            return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
        };
        // (A line at a time, by hand: no string streams in the program.)
        for (std::size_t at = 0, end; at < text.size(); at = end + 1) {
            end = text.find('\n', at);
            if (end == std::string::npos)
                end = text.size();
            std::string line = text.substr(at, end - at);
            line = line.substr(0, line.find('#'));
            const std::size_t equals = line.find('=');
            if (equals == std::string::npos)
                continue;
            const std::string name = lower(trim(line.substr(0, equals)));
            const std::string value = trim(line.substr(equals + 1));
            if (name == "title")
                info.title = upper(value);
            else if (name == "kind")
                info.kind = lower(value);
            else if (name == "games") {
                std::string id;
                for (const char ch : value + ",") {
                    if (ch == ',' || ch == ' ' || ch == '\t') {
                        if (!id.empty())
                            info.games.push_back(lower(id));
                        id.clear();
                    } else {
                        id += ch;
                    }
                }
            }
        }
        return info;
    }

    void addMod(const std::vector<const Found*>& files, std::string title, const std::string& key,
                const ModInfo& info = {})
    {
        Family family = Family::Doom;
        bool episode4 = false;
        unsigned needs = 0;
        std::vector<std::string> paths;
        for (const Found* f : files) {
            if (!f->scan.maps.empty())
                family = familyOf(f->scan);
            episode4 = episode4 || hasEpisodeMaps(f->scan, '4');
            needs |= needsOf(f->scan);
            paths.push_back(f->scan.path);
        }
        std::vector<std::string> maps;
        for (const Found* f : files)
            maps.insert(maps.end(), f->scan.maps.begin(), f->scan.maps.end());
        // A folder mod's .deh/.bex files, in name order.
        std::vector<std::string> patches;
        if (!files.empty() && !files.front()->folder.empty()) {
            auto deh = dehFiles_.find(files.front()->folder);
            if (deh != dehFiles_.end()) {
                patches = deh->second;
                std::sort(patches.begin(), patches.end());
            }
        }
        const bool gameplay = maps.empty() || (info.kind == "mod" || info.kind == "mods") ? true
                              : info.kind == "maps" || info.kind == "levels" ? false
                                                                             : isGameplayMod(files);
        // (Saves keep the folder's name: a title changed later loses none.)
        const std::string shown = info.title.empty() ? title : info.title;
        if (gameplay) {
            CatalogMod m;
            m.title = shown;
            m.key = key;
            m.games = info.games;
            m.files = std::move(paths);
            m.dehFiles = std::move(patches);
            m.fits = maps.empty()              ? ModFits::Any
                     : family == Family::Doom2 ? ModFits::Doom2
                                               : ModFits::Doom;
            m.needs = needs;
            // (Where it was listed before, with maps: a game of its own on
            // the best base, its saves under this id.)
            if (const Game* base = maps.empty() ? nullptr : baseFor(family, episode4)) {
                m.home = base->entry.key;
                m.homeSaveId = saveIdFor(title, key);
            }
            mods_.push_back(std::move(m));
            return;
        }
        CatalogEntry e = onBase(family, episode4, paths, std::move(title), key, maps);
        e.dehFiles = std::move(patches);
        e.saveId = saveIdFor(e.title, key);
        e.title = shown;
        e.needs |= needs;
        const std::vector<std::string> games = packGames(files, family, episode4, info);
        if (games.empty() || (e.needs & (kNeedsBaseGame | kNeedsFullGame))) {
            // (Its game not installed: listed, saying which it needs.)
            e.needs |= kNeedsBaseGame;
            groups_["LEVEL PACKS"].push_back(e);
            return;
        }
        CatalogMaps pack;
        pack.title = e.title;
        pack.games = games;
        pack.key = key;
        const auto count = static_cast<int>(e.maps.size());
        pack.detail = std::to_string(count) + (count == 1 ? " MAP" : " MAPS");
        pack.files = e.files;
        pack.dehFiles = e.dehFiles;
        pack.maps = e.maps;
        pack.fits = family == Family::Doom2 ? ModFits::Doom2 : ModFits::Doom;
        pack.episode4 = episode4;
        pack.ownOrder = std::any_of(files.begin(), files.end(),
                                    [](const Found* f) { return f->scan.umapinfo; });
        pack.needs = needs;
        // (Where it was listed before: a game of its own on the best base;
        // its saves follow it to a game it goes on.)
        const Game* base = baseFor(family, episode4);
        pack.home = base && std::find(games.begin(), games.end(), base->entry.key) != games.end()
                        ? base->entry.key
                        : games.front();
        pack.homeSaveId = e.saveId;
        maps_.push_back(std::move(pack));
    }

    // An official add-on of levels (the Master Levels, No Rest for the
    // Living, Legacy of Rust, SIGIL and SIGIL II): maps for DOOM's or DOOM
    // II's game, a level pack on it (on its MAPS page), loading `files`.
    // Listed as games of their own before: their saves (`saveId`) follow
    // them there. ownOrder: only its levels are listed (PROGRESS), as when
    // it was a game. Without its game: listed under LEVEL PACKS, greyed,
    // saying so.
    void addOfficialPack(const Found& f, std::vector<std::string> files, const std::string& title,
                         const std::string& saveId, Family family, bool ownOrder = true,
                         const std::string& kind = "MAPS")
    {
        const WadScan& w = f.scan;
        const std::string key = "addon:" + lower(f.rel);
        ModInfo info;
        info.games = {family == Family::Doom2 ? "doom2" : "doom"};
        const std::vector<std::string> games = packGames({&f}, family, false, info);
        if (games.empty()) {
            CatalogEntry e = onBase(family, false, files, title, key, w.maps);
            e.saveId = saveId;
            e.needs |= needsOf(w) | kNeedsBaseGame;
            groups_["LEVEL PACKS"].push_back(e);
            return;
        }
        CatalogMaps pack;
        pack.title = title;
        pack.key = key;
        pack.games = games;
        pack.maps = levelsInOrder(w.maps);
        const auto count = static_cast<int>(pack.maps.size());
        pack.detail = count == 1 ? pack.maps.front() : std::to_string(count) + " " + kind;
        pack.files = std::move(files);
        pack.fits = family == Family::Doom2 ? ModFits::Doom2 : ModFits::Doom;
        pack.ownOrder = ownOrder;
        pack.needs = needsOf(w);
        pack.official = true;
        // (On the game they ran on as games of their own.)
        const Game* base = baseFor(family, false);
        pack.home = base && std::find(games.begin(), games.end(), base->entry.key) != games.end()
                        ? base->entry.key
                        : games.front();
        pack.homeSaveId = saveId;
        maps_.push_back(std::move(pack));
    }

    // The games a level pack goes on: those its doompsp.txt names; else
    // those of its kind (DOOM's, DOOM II's or Final DOOM's, with episode 4
    // if it has one) missing the fewest of the textures and flats its maps
    // use (none, mostly: a DOOM II pack on DOOM II, not on Plutonia if it
    // uses a texture Plutonia lacks). A game's versions go together; and
    // id's games and Freedoom's are judged apart: Freedoom's Phase 1 has
    // DOOM II's textures too, and a single name DOOM lacks (nothing is drawn
    // there) took a DOOM pack from DOOM.
    std::vector<std::string> packGames(const std::vector<const Found*>& files, Family family,
                                       bool episode4, const ModInfo& info) const
    {
        std::set<std::string> own, wanted;
        for (const Found* f : files) {
            own.insert(f->scan.textures.begin(), f->scan.textures.end());
            wanted.insert(f->scan.wanted.begin(), f->scan.wanted.end());
        }
        for (const std::string& t : own)
            wanted.erase(t);
        struct Candidate
        {
            std::size_t missing;
            const CatalogEntry* game;
        };
        std::vector<Candidate> candidates;
        for (const Game& g : games_) {
            const CatalogEntry& game = g.entry;
            if (!info.games.empty()) {
                if (std::find(info.games.begin(), info.games.end(), game.gameId) !=
                        info.games.end() &&
                    game.mode != shareware)
                    candidates.push_back({0, &game});
                continue;
            }
            if (!game.takesMaps || (family == Family::Doom2) != (game.mode == commercial) ||
                (episode4 && game.mode == registered))
                continue;
            const auto found = gameTextures_.find(game.key);
            std::size_t missing = 0;
            for (const std::string& t : wanted)
                missing += found == gameTextures_.end() || !found->second.count(t) ? 1 : 0;
            candidates.push_back({missing, &game});
        }
        std::map<std::string, std::size_t> fewestOf;  // a game's best version's, by gameId
        std::size_t fewest[2] = {SIZE_MAX, SIZE_MAX}; // id's games', Freedoom's
        for (const Candidate& c : candidates) {
            const auto known = fewestOf.emplace(c.game->gameId, c.missing).first;
            known->second = std::min(known->second, c.missing);
            std::size_t& best = fewest[c.game->freedoom ? 1 : 0];
            best = std::min(best, c.missing);
        }
        std::vector<std::string> games;
        for (const Candidate& c : candidates)
            // (A slip of the author's, one name in many, decides nothing.)
            if ((fewestOf[c.game->gameId] - fewest[c.game->freedoom ? 1 : 0]) * 20 <= wanted.size())
                games.push_back(c.game->key);
        return games;
    }

    // No level a game plays through (MAP01-MAP32, E1M1-E9M9; maps past
    // those, as Crispy n Brutal's test map, are no levels), and no UMAPINFO
    // to make some: the mod changes how the game plays, not where.
    static bool isGameplayMod(const std::vector<const Found*>& files)
    {
        for (const Found* f : files) {
            if (f->scan.umapinfo && !f->scan.maps.empty())
                return false;
            for (const std::string& m : f->scan.maps)
                if (m[0] == 'E' || std::strtol(m.c_str() + 3, nullptr, 10) <= 32)
                    return false;
        }
        return true;
    }

    std::vector<Found> found_;
    std::map<std::string, std::string> id24res_; // folder (relative) -> id24res.wad path
    std::map<std::string, std::vector<std::string>> dehFiles_;  // by folder
    std::map<std::string, std::string> infoFiles_;              // doompsp.txt, by folder
    std::map<std::string, std::set<std::string>> gameTextures_; // each game's, by key
    std::vector<Game> games_;
    std::map<std::string, std::vector<CatalogEntry>> groups_;
    std::vector<CatalogMaps> maps_;
    std::vector<CatalogMod> mods_;
    std::map<std::string, int> versions_; // the games' editions (Edition), by key

    // --- The WADs' scans, kept (catalog.cache in the save directory) ----------
    //
    // Reading each WAD's directory is most of the catalogue's time (every
    // start, the launcher's return too): a WAD unchanged since (its size and
    // when it last changed the same) is taken as it was. One a line:
    // path<TAB>identity<TAB>flags<TAB>lumps<TAB>directory<TAB>maps<TAB>
    // textures<TAB>wanted (WadScan's, by spaces), under a
    // first line naming the format (kKeptFormat): a file of another format
    // (what a scan records changed) is read again whole, once.

    static constexpr const char* kKeptFormat = "# catalog.cache 4";

    static std::string keptPath()
    {
        return platform::fileSystem().saveDirectory() + "catalog.cache";
    }

    struct Kept
    {
        std::string identity;
        WadScan scan;
        bool used = false; // found this time
    };

    static unsigned flagsOf(const WadScan& w)
    {
        const bool bits[] = {w.valid,    w.iwad,      w.doomData, w.freedoom, w.freedm,
                             w.bfg,      w.rerelease, w.tnt,      w.plutonia, w.dehacked,
                             w.umapinfo, w.zdoom,     w.decorate};
        unsigned flags = 0;
        for (std::size_t b = 0; b < std::size(bits); ++b)
            flags |= bits[b] ? 1u << b : 0u;
        return flags;
    }

    static void setFlags(WadScan& w, unsigned flags)
    {
        bool* bits[] = {&w.valid,    &w.iwad,      &w.doomData, &w.freedoom, &w.freedm,
                        &w.bfg,      &w.rerelease, &w.tnt,      &w.plutonia, &w.dehacked,
                        &w.umapinfo, &w.zdoom,     &w.decorate};
        for (std::size_t b = 0; b < std::size(bits); ++b)
            *bits[b] = (flags >> b & 1u) != 0;
    }

    void readKept()
    {
        auto file = platform::fileSystem().open(keptPath(), platform::File::Mode::Read);
        if (!file || file->size() > (4 << 20))
            return;
        std::string text(static_cast<std::size_t>(file->size()), '\0');
        if (!file->readExact(text.data(), text.size()))
            return;
        const std::size_t first = text.find('\n');
        if (text.compare(0, first, kKeptFormat) != 0)
            return; // (another format: every WAD read again)
        std::size_t start = first + 1;
        while (start < text.size()) {
            std::size_t end = text.find('\n', start);
            if (end == std::string::npos)
                end = text.size();
            std::vector<std::string> f;
            std::size_t from = start;
            for (std::size_t tab; (tab = text.find('\t', from)) < end; from = tab + 1)
                f.push_back(text.substr(from, tab - from));
            f.push_back(text.substr(from, end - from));
            start = end + 1;
            if (f.size() != 8 || f[1].empty())
                continue;
            Kept k;
            k.identity = f[1];
            setFlags(k.scan, static_cast<unsigned>(std::strtoul(f[2].c_str(), nullptr, 16)));
            k.scan.lumpCount = static_cast<std::uint32_t>(std::strtoul(f[3].c_str(), nullptr, 10));
            k.scan.directoryOffset =
                static_cast<std::uint32_t>(std::strtoul(f[4].c_str(), nullptr, 10));
            auto words = [](const std::string& field, std::vector<std::string>& out) {
                for (std::size_t s = 0; s < field.size();) {
                    std::size_t space = field.find(' ', s);
                    if (space == std::string::npos)
                        space = field.size();
                    if (space > s)
                        out.push_back(field.substr(s, space - s));
                    s = space + 1;
                }
            };
            words(f[5], k.scan.maps);
            words(f[6], k.scan.textures);
            words(f[7], k.scan.wanted);
            kept_[f[0]] = std::move(k);
        }
    }

    void writeKept() const
    {
        std::string text = std::string(kKeptFormat) + "\n";
        for (const auto& [rel, k] : kept_) {
            if (!k.used)
                continue;
            char numbers[48];
            std::snprintf(numbers, sizeof(numbers), "%x\t%u\t%u", flagsOf(k.scan),
                          static_cast<unsigned>(k.scan.lumpCount),
                          static_cast<unsigned>(k.scan.directoryOffset));
            text += rel + "\t" + k.identity + "\t" + numbers + "\t";
            for (const std::vector<std::string>* words :
                 {&k.scan.maps, &k.scan.textures, &k.scan.wanted}) {
                if (words != &k.scan.maps)
                    text += '\t';
                for (std::size_t m = 0; m < words->size(); ++m)
                    text += (m ? " " : "") + (*words)[m];
            }
            text += '\n';
        }
        if (auto file = platform::fileSystem().open(keptPath(), platform::File::Mode::Write))
            file->write(text.data(), text.size());
    }

    // A WAD's scan: kept, if it is unchanged; else read (and kept).
    WadScan scanOf(const std::string& rel)
    {
        ++wads_;
        const std::string path = platform::fileSystem().dataDirectory() + rel;
        const std::string identity = D_ListedIdentity(path);
        auto found = kept_.find(rel);
        if (!identity.empty() && found != kept_.end() && found->second.identity == identity) {
            if (!found->second.used) {
                found->second.used = true;
                ++used_;
            }
            WadScan scan = found->second.scan;
            scan.path = path;
            return scan;
        }
        WadScan scan = D_ScanWad(path);
        ++read_;
        if (!identity.empty()) {
            Kept& k = kept_[rel];
            if (!k.used)
                ++used_;
            k = {identity, scan, true};
            keptChanged_ = true;
        }
        return scan;
    }

    std::map<std::string, Kept> kept_;
    std::size_t used_ = 0; // of kept_, the WADs still there
    bool keptChanged_ = false;
    int wads_ = 0, read_ = 0; // (the log's)

    CatalogProgress progress_;
    std::vector<std::pair<std::string, std::string>> files_; // (path, its folder), as found
};

} // namespace

namespace {

// A lump's 8-character name at p, in capitals ("": none, or "-").
std::string lumpName(const unsigned char* p)
{
    std::string name;
    for (int i = 0; i < 8 && p[i]; ++i)
        name += static_cast<char>(std::toupper(p[i]));
    return name == "-" ? std::string() : name;
}

// The textures (TEXTURE1/2) and flats (between F_ and FF_ markers) a WAD
// has, and the names its maps' walls (SIDEDEFS) and floors (SECTORS) use.
void scanTextures(platform::File& file, const std::vector<unsigned char>& directory, WadScan& w)
{
    std::set<std::string> own, used;
    std::vector<unsigned char> lump;
    auto read = [&](std::uint32_t position, std::uint32_t size, std::uint32_t most) {
        lump.resize(size);
        return size <= most && file.seek(position) && file.readExact(lump.data(), size);
    };
    bool flats = false;
    for (std::size_t at = 0; at + 16 <= directory.size(); at += 16) {
        const std::uint32_t position = readLE32(&directory[at]);
        const std::uint32_t size = readLE32(&directory[at + 4]);
        const std::string name = lumpName(&directory[at + 8]);
        if (name == "F_START" || name == "FF_START") {
            flats = true;
        } else if (name == "F_END" || name == "FF_END") {
            flats = false;
        } else if (flats && size == 4096) {
            own.insert(name);
        } else if ((name == "TEXTURE1" || name == "TEXTURE2") && size >= 4 &&
                   read(position, size, 1u << 20)) {
            const std::uint32_t count = readLE32(lump.data());
            for (std::uint32_t t = 0; t < count && 4 + 4 * t + 4 <= size; ++t) {
                const std::uint32_t offset = readLE32(&lump[4 + 4 * t]);
                if (offset + 8 <= size)
                    own.insert(lumpName(&lump[offset]));
            }
        } else if (!w.maps.empty() && name == "SIDEDEFS" && size % 30 == 0 &&
                   read(position, size, 8u << 20)) {
            for (std::uint32_t s = 0; s < size; s += 30)
                for (const std::uint32_t field : {4u, 12u, 20u})
                    used.insert(lumpName(&lump[s + field]));
        } else if (!w.maps.empty() && name == "SECTORS" && size % 26 == 0 &&
                   read(position, size, 4u << 20)) {
            for (std::uint32_t s = 0; s < size; s += 26)
                for (const std::uint32_t field : {4u, 12u})
                    used.insert(lumpName(&lump[s + field]));
        }
    }
    used.erase("");
    own.erase("");
    w.textures.assign(own.begin(), own.end());
    for (const std::string& name : used)
        if (!own.count(name))
            w.wanted.push_back(name);
}

} // namespace

WadScan D_ScanWad(const std::string& path)
{
    WadScan w;
    w.path = path;
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    unsigned char header[12];
    if (!file || !file->readExact(header, sizeof(header)))
        return w;
    if (std::memcmp(header, "IWAD", 4) != 0 && std::memcmp(header, "PWAD", 4) != 0)
        return w;
    w.iwad = header[0] == 'I';
    const std::uint32_t count = readLE32(header + 4);
    w.lumpCount = count;
    w.directoryOffset = readLE32(header + 8);
    if (count > 65536 || !file->seek(readLE32(header + 8)))
        return w;
    std::vector<unsigned char> directory(static_cast<std::size_t>(count) * 16);
    if (!file->readExact(directory.data(), directory.size()))
        return w;
    w.valid = true;
    bool stbar = false, playpal = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        char name[9] = {};
        std::memcpy(name, &directory[i * 16 + 8], 8);
        for (char& c : name)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (isMapName(name))
            w.maps.emplace_back(name);
        else if (!std::strcmp(name, "STBAR"))
            stbar = true;
        else if (!std::strcmp(name, "PLAYPAL"))
            playpal = true;
        else if (!std::strcmp(name, "FREEDOOM"))
            w.freedoom = true;
        else if (!std::strcmp(name, "FREEDM"))
            w.freedm = true;
        else if (!std::strcmp(name, "DMENUPIC"))
            w.bfg = true;
        else if (!std::strcmp(name, "REDTNT2"))
            w.tnt = true;
        else if (!std::strcmp(name, "CAMO1"))
            w.plutonia = true;
        else if (!std::strcmp(name, "DEHACKED"))
            w.dehacked = true;
        else if (!std::strcmp(name, "UMAPINFO"))
            w.umapinfo = true;
        else if (!std::strcmp(name, "GAMECONF"))
            w.rerelease = true;
        // Hexen-format or UDMF maps, ZScript: only ZDoom-family ports. (A
        // MAPINFO or ZMAPINFO alone is an extra for those ports; DECORATE
        // too, beside a DEHACKED patch: needsOf.)
        else if (!std::strcmp(name, "BEHAVIOR") || !std::strcmp(name, "TEXTMAP") ||
                 !std::strcmp(name, "ZSCRIPT"))
            w.zdoom = true;
        else if (!std::strcmp(name, "DECORATE"))
            w.decorate = true;
    }
    w.doomData = stbar && playpal;
    scanTextures(*file, directory, w); // (without maps: a pack's textures, in a WAD of their own)
    return w;
}

CatalogCacheUse D_CatalogCacheUse()
{
    return g_cacheUse;
}

std::string D_FileIdentity(const std::string& path)
{
    auto& files = platform::fileSystem();
    return identityOf(files.fileSize(path), files.modifiedTime(path));
}

std::string D_ListedIdentity(const std::string& path)
{
    const auto found = g_listed.find(path);
    return found != g_listed.end() ? found->second : D_FileIdentity(path);
}

Catalog D_BuildCatalog(const CatalogProgress& progress)
{
    return Builder(progress).build();
}

std::vector<std::string> D_LevelsInOrder(std::vector<std::string> maps)
{
    return levelsInOrder(std::move(maps));
}

std::string D_SaveIdFor(const std::string& name, const std::string& key)
{
    return saveIdFor(name, key);
}

std::string D_DescribeNeeds(unsigned needs)
{
    if (needs & kNeedsBaseGame)
        return "NEEDS ITS BASE GAME";
    if (needs & kNeedsFullGame)
        return "NEEDS THE FULL GAME, NOT SHAREWARE";
    if (needs & kNeedsZdoom)
        return "MADE FOR GZDOOM/ZDOOM";
    if (needs & kNeedsId24)
        return "NEEDS THE 2024 RE-RELEASE ENGINE";
    if (needs & kNeedsEpisode5)
        return "NEEDS EPISODE 5 SUPPORT (UMAPINFO)";
    std::string what;
    auto add = [&what](const char* s) {
        what += what.empty() ? "NEEDS " : " + ";
        what += s;
    };
    if (needs & kNeedsDehacked)
        add("DEHACKED");
    if (needs & kNeedsUmapinfo)
        add("UMAPINFO");
    if (needs & kNeedsBoom)
        add("BOOM");
    return what;
}

namespace {

constexpr std::uint32_t kFnvBasis = 2166136261u;

void fnv(std::uint32_t& h, const void* data, std::size_t size)
{
    const auto* p = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i)
        h = (h ^ p[i]) * 16777619u;
}

void fnvU32(std::uint32_t& h, std::uint32_t v)
{
    const unsigned char b[4] = {static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8),
                                static_cast<unsigned char>(v >> 16),
                                static_cast<unsigned char>(v >> 24)};
    fnv(h, b, sizeof(b));
}

std::uint32_t readLe32(const unsigned char* p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

// One WAD's part: its lump directory (names upper-cased, as the game
// reads them, and sizes); a file that is no WAD, its name and size.
std::uint32_t wadFingerprint(const std::string& path)
{
    std::uint32_t h = kFnvBasis;
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return h;
    unsigned char header[12];
    const bool isWad = file->size() >= 12 && file->readExact(header, sizeof(header)) &&
                       (std::memcmp(header, "IWAD", 4) == 0 || std::memcmp(header, "PWAD", 4) == 0);
    if (!isWad) {
        std::string name = path.substr(path.find_last_of("/\\") + 1);
        for (char& c : name)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        fnv(h, name.data(), name.size());
        fnvU32(h, static_cast<std::uint32_t>(file->size()));
        return h;
    }
    const std::uint32_t count = readLe32(header + 4);
    const std::uint32_t offset = readLe32(header + 8);
    if (count > 65536 || !file->seek(offset))
        return h;
    std::vector<unsigned char> directory(static_cast<std::size_t>(count) * 16);
    if (!file->readExact(directory.data(), directory.size()))
        return h;
    for (std::uint32_t i = 0; i < count; ++i) {
        const unsigned char* lump = &directory[static_cast<std::size_t>(i) * 16];
        char name[8] = {};
        for (int c = 0; c < 8 && lump[8 + c]; ++c)
            name[c] = static_cast<char>(std::toupper(lump[8 + c]));
        fnv(h, name, sizeof(name));
        fnvU32(h, readLe32(lump + 4));
    }
    return h;
}

std::uint32_t patchFingerprint(const std::string& path)
{
    std::uint32_t h = kFnvBasis;
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return h;
    std::vector<char> text(static_cast<std::size_t>(file->size()));
    if (file->readExact(text.data(), text.size()))
        fnv(h, text.data(), text.size());
    return h;
}

std::map<std::string, std::uint32_t>& rememberedFingerprints()
{
    static std::map<std::string, std::uint32_t> known;
    return known;
}

std::uint32_t remembered(const std::string& path, bool patch)
{
    std::map<std::string, std::uint32_t>& known = rememberedFingerprints();
    const std::string key = (patch ? "p:" : "w:") + path;
    const auto found = known.find(key);
    if (found != known.end())
        return found->second;
    const std::uint32_t h = patch ? patchFingerprint(path) : wadFingerprint(path);
    known.emplace(key, h);
    return h;
}

} // namespace

std::uint32_t D_FilesFingerprint(const std::vector<std::string>& wads,
                                 const std::vector<std::string>& patches)
{
    std::uint32_t h = kFnvBasis;
    for (const std::string& wad : wads)
        fnvU32(h, remembered(wad, false));
    fnvU32(h, static_cast<std::uint32_t>(patches.size()));
    for (const std::string& patch : patches)
        fnvU32(h, remembered(patch, true));
    return h;
}

std::uint32_t D_WadFingerprint(const std::string& path)
{
    return remembered(path, false);
}

void D_KnowWadFingerprint(const std::string& path, std::uint32_t fingerprint)
{
    rememberedFingerprints()["w:" + path] = fingerprint;
}

void D_ForgetFingerprints()
{
    rememberedFingerprints().clear();
}

std::uint32_t D_EntryFingerprint(const CatalogEntry& entry)
{
    std::vector<std::string> wads{entry.iwad};
    wads.insert(wads.end(), entry.files.begin(), entry.files.end());
    std::vector<std::string> patches = entry.dehFiles;
    for (const CatalogMod& m : entry.mods) {
        wads.insert(wads.end(), m.files.begin(), m.files.end());
        patches.insert(patches.end(), m.dehFiles.begin(), m.dehFiles.end());
    }
    return D_FilesFingerprint(wads, patches);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_cacheUse, g_listed);

} // namespace engine
