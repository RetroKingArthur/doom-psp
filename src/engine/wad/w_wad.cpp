// SPDX-License-Identifier: GPL-2.0-or-later
//
// DESCRIPTION:
//	WAD archive access: builds the lump directory from IWAD/PWAD files and
//	caches lumps in the zone. File access goes through platform::FileSystem.
//
// Copyright (C) 1993-1996 by id Software, Inc.
//

#include "wad/w_wad.h"
#include "core/per_game.h"

#include "core/doomtype.h"
#include "sys/i_system.h"
#include "core/m_swap.h"
#include "core/z_zone.h"

#include "platform/Platform.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <strings.h>
#include <memory>
#include <string>
#include <vector>

namespace engine {


//
// GLOBALS
//

// Location of each lump on disk.
static lumpinfo_t* lumpDirectory;
const lumpinfo_t* const& lumpinfo = lumpDirectory;
static int numlumps;
static void** lumpcache;

namespace {

std::vector<std::unique_ptr<platform::File>> g_sources;
std::vector<std::string> g_sourcePaths; // (each source's file)
std::vector<lumpinfo_t> g_lumps;
std::vector<void*> g_cache;

// Name lookup: hash buckets heading chains through lumpinfo_t::next.
constexpr unsigned kHashBuckets = 1024;
std::vector<int> g_hashHeads;

// Uppercased, NUL-padded 8 character lump name.
struct LumpName
{
    char text[8];

    explicit LumpName(const char* name)
    {
        std::memset(text, 0, sizeof(text));
        for (int i = 0; i < 8 && name[i]; ++i)
            text[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[i])));
    }

    bool matches(const char* other) const
    {
        for (int i = 0; i < 8; ++i) {
            const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(other[i])));
            if (c != text[i])
                return false;
            if (c == 0)
                return true;
        }
        return true;
    }

    unsigned hash() const
    {
        unsigned h = 2166136261u; // FNV-1a
        for (char c : text) {
            if (!c)
                break;
            h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
        }
        return h % kHashBuckets;
    }
};

bool hasWadExtension(const std::string& path)
{
    if (path.size() < 4)
        return false;
    std::string ext = path.substr(path.size() - 4);
    for (char& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".wad";
}

// "dir/foo.lmp" -> "FOO"
void extractFileBase(const std::string& path, char dest[8])
{
    const auto slash = path.find_last_of("/\\:");
    std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
    base = base.substr(0, base.find('.'));
    if (base.size() > 8)
        I_Error("Filename base of %s >8 chars", path.c_str());
    std::memset(dest, 0, 8);
    for (std::size_t i = 0; i < base.size(); ++i)
        dest[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(base[i])));
}

void addFile(const std::string& filename)
{
    auto file = platform::fileSystem().open(filename, platform::File::Mode::Read);
    if (!file) {
        I_Printf(" couldn't open %s\n", filename.c_str());
        return;
    }
    I_Printf(" adding %s\n", filename.c_str());

    const int source = static_cast<int>(g_sources.size());

    if (!hasWadExtension(filename)) {
        // Single lump file.
        lumpinfo_t lump{};
        extractFileBase(filename, lump.name);
        lump.source = source;
        lump.position = 0;
        lump.size = static_cast<int>(file->size());
        g_lumps.push_back(lump);
    } else {
        wadinfo_t header{};
        if (!file->readExact(&header, sizeof(header)))
            I_Error("Wad file %s is truncated", filename.c_str());
        if (std::strncmp(header.identification, "IWAD", 4) != 0 &&
            std::strncmp(header.identification, "PWAD", 4) != 0) {
            I_Error("Wad file %s doesn't have IWAD or PWAD id", filename.c_str());
        }

        const int count = LONG(header.numlumps);
        std::vector<filelump_t> directory(static_cast<std::size_t>(count));
        if (!file->seek(LONG(header.infotableofs)) ||
            !file->readExact(directory.data(), directory.size() * sizeof(filelump_t))) {
            I_Error("Wad file %s has a bad directory", filename.c_str());
        }

        g_lumps.reserve(g_lumps.size() + directory.size());
        for (const filelump_t& entry : directory) {
            lumpinfo_t lump{};
            std::memcpy(lump.name, entry.name, 8);
            lump.source = source;
            lump.position = LONG(entry.filepos);
            lump.size = LONG(entry.size);
            g_lumps.push_back(lump);
        }
    }

    g_sources.push_back(std::move(file));
    g_sourcePaths.push_back(filename);
}

bool nameIs(const lumpinfo_t& lump, const char* name)
{
    return strncasecmp(lump.name, name, 8) == 0;
}

// Boom's resource merging: the flats (or sprites) of every WAD into one
// block, as the engine finds them between one pair of markers. Without it a
// PWAD's own FF_START/FF_END flats (most mods since the 1990s, SIGIL II)
// get numbers past the end of the flat table. The merged block goes at the
// end, named by `start`/`end`, its lumps in load order (later ones override
// by name). Done only when several WADs have a block: an IWAD alone keeps
// its lump numbering.
void coalesce(const char* start, const char* altStart, const char* end, const char* altEnd)
{
    int blocks = 0;
    for (const lumpinfo_t& lump : g_lumps)
        blocks += nameIs(lump, start) || nameIs(lump, altStart);
    if (blocks <= 1)
        return;
    std::vector<lumpinfo_t> others;
    std::vector<lumpinfo_t> marked;
    lumpinfo_t startMarker{};
    lumpinfo_t endMarker{};
    bool inside = false;
    for (const lumpinfo_t& lump : g_lumps) {
        if (nameIs(lump, start) || nameIs(lump, altStart)) {
            if (!startMarker.name[0])
                startMarker = lump;
            inside = true;
        } else if (nameIs(lump, end) || nameIs(lump, altEnd)) {
            endMarker = lump;
            inside = false;
        } else
            (inside ? marked : others).push_back(lump);
    }
    std::memset(startMarker.name, 0, sizeof(startMarker.name));
    std::memcpy(startMarker.name, start, std::strlen(start));
    std::memset(endMarker.name, 0, sizeof(endMarker.name));
    std::memcpy(endMarker.name, end, std::strlen(end));
    endMarker.size = startMarker.size = 0;
    g_lumps = std::move(others);
    g_lumps.push_back(startMarker);
    g_lumps.insert(g_lumps.end(), marked.begin(), marked.end());
    g_lumps.push_back(endMarker);
}

// Each lump's namespace, from the markers around it (after coalesce(): the
// merged blocks hold lumps of several files).
void markNamespaces()
{
    int current = kNsGlobal;
    for (int i = 0; i < numlumps; ++i) {
        lumpinfo_t& l = g_lumps[static_cast<std::size_t>(i)];
        const auto is = [&l](const char* marker) { return LumpName(marker).matches(l.name); };
        if (is("F_START") || is("FF_START"))
            current = kNsFlats;
        else if (is("S_START") || is("SS_START"))
            current = kNsSprites;
        else if (is("C_START"))
            current = kNsColormaps;
        else if (is("F_END") || is("FF_END") || is("S_END") || is("SS_END") || is("C_END")) {
            l.nameSpace = kNsGlobal;
            current = kNsGlobal;
            continue;
        }
        l.nameSpace = current;
    }
}

void buildHashChains()
{
    g_hashHeads.assign(kHashBuckets, -1);
    // Iterating forwards and pushing on the chain head makes later lumps
    // shadow earlier ones, as in the original backwards linear search.
    for (int i = 0; i < numlumps; ++i) {
        const unsigned bucket = LumpName(lumpDirectory[i].name).hash();
        lumpDirectory[i].next = g_hashHeads[bucket];
        g_hashHeads[bucket] = i;
    }
}

} // namespace

//
// W_InitMultipleFiles
//
void W_InitMultipleFiles(const char* const* filenames)
{
    g_sources.clear();
    g_sourcePaths.clear();
    g_lumps.clear();

    for (; *filenames; ++filenames)
        addFile(*filenames);

    if (g_lumps.empty())
        I_Error("W_InitFiles: no files found");

    coalesce("F_START", "FF_START", "F_END", "FF_END");
    coalesce("S_START", "SS_START", "S_END", "SS_END");

    lumpDirectory = g_lumps.data();
    numlumps = static_cast<int>(g_lumps.size());

    g_cache.assign(g_lumps.size(), nullptr);
    lumpcache = g_cache.data();

    markNamespaces();
    buildHashChains();
}

// Development map reloading is not supported.
void W_Reload() {}

int W_CheckNumForName(const char* name)
{
    const LumpName key(name);
    if (g_hashHeads.empty())
        return -1;
    for (int i = g_hashHeads[key.hash()]; i != -1; i = lumpDirectory[i].next) {
        if (key.matches(lumpDirectory[i].name))
            return i;
    }
    return -1;
}

int W_CheckNumForNameIn(const char* name, LumpNamespace nameSpace)
{
    const LumpName key(name);
    if (g_hashHeads.empty())
        return -1;
    for (int i = g_hashHeads[key.hash()]; i != -1; i = lumpDirectory[i].next) {
        if (lumpDirectory[i].nameSpace == nameSpace && key.matches(lumpDirectory[i].name))
            return i;
    }
    return -1;
}

int W_GetNumForName(const char* name)
{
    const int i = W_CheckNumForName(name);
    if (i == -1)
        I_Error("W_GetNumForName: %.8s not found!", name);
    return i;
}

int W_NumSources()
{
    return static_cast<int>(g_sourcePaths.size());
}

const std::string& W_SourcePath(int source)
{
    return g_sourcePaths[static_cast<std::size_t>(source)];
}

int W_NumLumps()
{
    return numlumps;
}

int W_LumpLength(int lump)
{
    if (lump < 0 || lump >= numlumps)
        I_Error("W_LumpLength: %i >= numlumps", lump);
    return lumpDirectory[lump].size;
}

namespace {
WadReadStats g_readStats;
} // namespace

const WadReadStats& W_ReadStats()
{
    return g_readStats;
}

void W_ReadLump(int lump, void* dest)
{
    if (lump < 0 || lump >= numlumps)
        I_Error("W_ReadLump: %i >= numlumps", lump);

    auto& clock = platform::system();
    const std::uint64_t start = clock.microseconds();
    const lumpinfo_t& l = lumpDirectory[lump];
    platform::File& file = *g_sources[static_cast<std::size_t>(l.source)];
    const std::size_t got =
        file.seek(l.position) ? file.read(dest, static_cast<std::size_t>(l.size)) : 0;
    if (got < static_cast<std::size_t>(l.size))
        I_Error("W_ReadLump: only read %i of %i on lump %i", static_cast<int>(got), l.size, lump);
    ++g_readStats.reads;
    g_readStats.bytes += got;
    g_readStats.micros += clock.microseconds() - start;
}

int W_ReadLumpPart(int lump, int offset, int bytes, void* dest)
{
    if (lump < 0 || lump >= numlumps)
        I_Error("W_ReadLumpPart: %i >= numlumps", lump);
    const lumpinfo_t& l = lumpDirectory[lump];
    if (lumpcache[lump]) {
        bytes = std::max(0, std::min(bytes, l.size - offset));
        std::memcpy(dest, static_cast<const byte*>(lumpcache[lump]) + offset,
                    static_cast<std::size_t>(bytes));
        return bytes;
    }
    bytes = std::max(0, std::min(bytes, l.size - offset));
    auto& clock = platform::system();
    const std::uint64_t start = clock.microseconds();
    platform::File& file = *g_sources[static_cast<std::size_t>(l.source)];
    const std::size_t got =
        file.seek(l.position + offset) ? file.read(dest, static_cast<std::size_t>(bytes)) : 0;
    ++g_readStats.reads;
    g_readStats.bytes += got;
    g_readStats.micros += clock.microseconds() - start;
    return static_cast<int>(got);
}

void* W_CacheLumpNum(int lump, int tag)
{
    if (static_cast<unsigned>(lump) >= static_cast<unsigned>(numlumps))
        I_Error("W_CacheLumpNum: %i >= numlumps", lump);

    if (!lumpcache[lump]) {
        Z_Malloc(W_LumpLength(lump), tag, static_cast<void*>(&lumpcache[lump]));
        W_ReadLump(lump, lumpcache[lump]);
    } else if (tag < Z_Tag(lumpcache[lump])) {
        // Only ever held longer (a lower tag): one that holds it already
        // (PU_STATIC: the ID24 status bar's graphics) keeps it, whoever asks
        // for it after for less (the renderer's and the HUD's PU_CACHE: a
        // key's sprite in view). Lowered, it was purged under its holder on
        // a full zone (a PSP-1000's 32 MB: a crash drawing the status bar).
        Z_ChangeTag(lumpcache[lump], tag);
    }
    return lumpcache[lump];
}

void* W_CacheLumpName(const char* name, int tag)
{
    return W_CacheLumpNum(W_GetNumForName(name), tag);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_hashHeads, g_readStats, g_sourcePaths, g_cache, g_lumps, g_sources, lumpDirectory,
         numlumps, lumpcache);

} // namespace engine
