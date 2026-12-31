// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/model/wad_scan.h"

#include "game/d_catalog.h"
#include "game/m_misc.h"
#include "launcher/games/wad_reader.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace engine::launcher {

std::string fullPath(const std::string& path)
{
    return path.front() == '/' || path.find(':') != std::string::npos
               ? path
               : platform::fileSystem().dataDirectory() + path;
}

std::string upperName(const std::string& path)
{
    std::string name = path.substr(path.find_last_of('/') + 1);
    for (char& c : name)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return name;
}

void WadScan::scan(const std::vector<std::string>& paths,
                   const std::function<void(int, int)>& progress)
{
    if (done_)
        return;
    done_ = true;
    const std::uint64_t began = platform::system().microseconds();
    int read = 0;
    const std::string& dir = platform::fileSystem().dataDirectory();
    std::map<std::string, ScannedWad> cache = readCache();
    bool changed = false;
    std::vector<std::string> seen, seenRel;
    std::vector<std::uint32_t> songSets, fonts; // each once
    int done = 0;
    for (const std::string& path : paths) {
        if (progress)
            progress(done++, static_cast<int>(paths.size()));
        if (path.empty() || std::find(seen.begin(), seen.end(), path) != seen.end())
            continue;
        seen.push_back(path);
        const std::string rel =
            path.compare(0, dir.size(), dir) == 0 ? path.substr(dir.size()) : path;
        seenRel.push_back(rel);
        // Known and unchanged: from the cache; else read.
        ScannedWad& scanned = cache[rel];
        // (Its size and time, as the catalogue's listing told them; else its
        // header.)
        std::string identity = D_ListedIdentity(path);
        if (identity.empty())
            identity = WadReader::identity(path);
        if (identity.empty() || scanned.identity != identity) {
            WadReader reader(path);
            ++read;
            scanned.identity = identity;
            scanned.songs = reader.names("D_");
            scanned.music = reader.musicHash();
            scanned.font = reader.fontHash();
            scanned.fingerprint = 0; // (read again, below)
            changed = true;
        }
        // Its part of the games' fingerprints (ONLINE finds the
        // games hosts play by them): kept, so a search reads no
        // WAD it knows.
        if (scanned.fingerprint == 0) {
            scanned.fingerprint = D_WadFingerprint(path);
            changed = true;
        } else {
            D_KnowWadFingerprint(path, scanned.fingerprint);
        }
        if (scanned.music &&
            std::find(songSets.begin(), songSets.end(), scanned.music) == songSets.end()) {
            songSets.push_back(scanned.music);
            musicWads_.push_back({rel, scanned.songs});
        }
        if (scanned.font && std::find(fonts.begin(), fonts.end(), scanned.font) == fonts.end()) {
            fonts.push_back(scanned.font);
            fontWads_.push_back(rel);
        }
    }
    // WADs no longer there: forgotten.
    for (auto it = cache.begin(); it != cache.end();) {
        if (std::find(seenRel.begin(), seenRel.end(), it->first) == seenRel.end()) {
            it = cache.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed)
        writeCache(cache);
    I_Printf("songs and fonts: %d WADs, %d read, %d unchanged (scan.cache), in %d ms\n",
             static_cast<int>(seen.size()), read, static_cast<int>(seen.size()) - read,
             static_cast<int>((platform::system().microseconds() - began) / 1000));
    scanned_ = std::move(cache);
}

ScannedWad WadScan::of(const std::string& path) const
{
    const auto found = scanned_.find(path);
    return found == scanned_.end() ? ScannedWad() : found->second;
}

std::string WadScan::cachePath()
{
    return platform::fileSystem().saveDirectory() + "scan.cache";
}

std::map<std::string, ScannedWad> WadScan::readCache()
{
    std::map<std::string, ScannedWad> cache;
    auto file = platform::fileSystem().open(cachePath(), platform::File::Mode::Read);
    if (!file || file->size() > (1 << 20))
        return cache;
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    if (!file->readExact(text.data(), text.size()))
        return cache;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::vector<std::string> fields;
        std::size_t f = start;
        for (std::size_t tab; (tab = text.find('\t', f)) < end; f = tab + 1)
            fields.push_back(text.substr(f, tab - f));
        fields.push_back(text.substr(f, end - f));
        // (5 fields before fingerprints were kept: read, its fingerprint
        // made once.)
        if (fields.size() == 5 || fields.size() == 6) {
            ScannedWad& w = cache[fields[0]];
            w.identity = fields[1];
            w.music = static_cast<std::uint32_t>(std::strtoul(fields[2].c_str(), nullptr, 16));
            w.font = static_cast<std::uint32_t>(std::strtoul(fields[3].c_str(), nullptr, 16));
            if (fields.size() == 6)
                w.fingerprint =
                    static_cast<std::uint32_t>(std::strtoul(fields[5].c_str(), nullptr, 16));
            for (std::size_t s = 0; s < fields[4].size();) {
                std::size_t space = fields[4].find(' ', s);
                if (space == std::string::npos)
                    space = fields[4].size();
                if (space > s)
                    w.songs.push_back(fields[4].substr(s, space - s));
                s = space + 1;
            }
        }
        start = end + 1;
    }
    return cache;
}

void WadScan::writeCache(const std::map<std::string, ScannedWad>& cache)
{
    std::string text;
    char hashes[32];
    for (const auto& [path, w] : cache) {
        if (w.identity.empty())
            continue; // (gone: forgotten)
        std::snprintf(hashes, sizeof(hashes), "%08x\t%08x", static_cast<unsigned>(w.music),
                      static_cast<unsigned>(w.font));
        text += path + "\t" + w.identity + "\t" + hashes + "\t";
        for (std::size_t i = 0; i < w.songs.size(); ++i)
            text += (i ? " " : "") + w.songs[i];
        std::snprintf(hashes, sizeof(hashes), "\t%08x", static_cast<unsigned>(w.fingerprint));
        text += hashes;
        text += '\n';
    }
    M_WriteFile(cachePath().c_str(), text.data(), static_cast<int>(text.size()));
}

} // namespace engine::launcher
