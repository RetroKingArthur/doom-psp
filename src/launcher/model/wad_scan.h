// SPDX-License-Identifier: GPL-2.0-or-later
//
// The WADs scanned once, as the launcher starts: each one's songs, font and
// fingerprint (the launcher's music and font, ONLINE's games found by
// fingerprint), kept in scan.cache (the save directory: a line a WAD, its
// fields tab-separated), so a WAD unchanged is not read again.
//
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace engine::launcher {

// A WAD you have with songs (the launcher's music).
struct MusicWad
{
    std::string path;               // under the data directory (the setting)
    std::vector<std::string> songs; // lump names, D_...
};

// What the scan learnt of a WAD.
struct ScannedWad
{
    std::string identity; // WadReader::identity: unchanged since?
    std::vector<std::string> songs;
    std::uint32_t music = 0, font = 0;
    std::uint32_t fingerprint = 0; // D_WadFingerprint (0: not yet)
};

// A path under the data directory made whole (one already whole: as it is).
std::string fullPath(const std::string& path);
// A file's name in upper case, without its folders.
std::string upperName(const std::string& path);

class WadScan
{
public:
    bool done() const { return done_; }
    // The WADs (whole paths), each once: scanned (once). progress: told
    // how many of them are done, of how many.
    void scan(const std::vector<std::string>& paths,
              const std::function<void(int, int)>& progress = {});
    // Those with songs (each set of songs once), those with a font (under
    // the data directory).
    const std::vector<MusicWad>& musicWads() const { return musicWads_; }
    const std::vector<std::string>& fontWads() const { return fontWads_; }
    // What it learnt of one (its path under the data directory).
    ScannedWad of(const std::string& path) const;

private:
    static std::string cachePath();
    static std::map<std::string, ScannedWad> readCache();
    static void writeCache(const std::map<std::string, ScannedWad>& cache);

    bool done_ = false;
    std::vector<MusicWad> musicWads_;
    std::vector<std::string> fontWads_;
    std::map<std::string, ScannedWad> scanned_; // every WAD scanned, by path
};

} // namespace engine::launcher
