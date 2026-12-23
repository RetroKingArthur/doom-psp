// SPDX-License-Identifier: GPL-2.0-or-later
//
// The levels finished at each skill (d_records.h).
#include "game/d_records.h"
#include "core/per_game.h"

#include "game/d_files.h"
#include "game/d_cache.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstdlib>

namespace engine {

namespace {

std::string g_game = "GAME";

std::string recordsDir()
{
    return GameFiles::recordsFolder();
}

// (A game's folder name is letters and digits: no other's has the dot.)
std::string recordsFile(const std::string& game, RecordKind kind)
{
    return recordsDir() + DC_GameFolder(game) +
           (kind == RecordKind::Hardcore ? ".HARDCORE.TXT" : ".TXT");
}

} // namespace

void DR_SetGame(const std::string& game)
{
    g_game = game;
}

std::array<std::vector<std::string>, kRecordSkills> DR_Read(const std::string& game,
                                                            RecordKind kind)
{
    std::array<std::vector<std::string>, kRecordSkills> finished;
    auto file = platform::fileSystem().open(recordsFile(game, kind), platform::File::Mode::Read);
    if (!file || file->size() <= 0 || file->size() > (1 << 20))
        return finished;
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    if (!file->readExact(text.data(), text.size()))
        return finished;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        // "<skill 1-5> <map>" (anything else: skipped)
        const std::size_t space = line.find(' ');
        if (space == std::string::npos)
            continue;
        const int skill =
            static_cast<int>(std::strtol(line.substr(0, space).c_str(), nullptr, 10)) - 1;
        std::string map = line.substr(space + 1);
        while (!map.empty() && (map.back() == '\r' || map.back() == ' '))
            map.pop_back();
        if (skill < 0 || skill >= kRecordSkills || map.empty() || map.size() > 8)
            continue;
        auto& maps = finished[static_cast<std::size_t>(skill)];
        if (std::find(maps.begin(), maps.end(), map) == maps.end())
            maps.push_back(map);
    }
    return finished;
}

void DR_Finished(int skill, const std::string& map, RecordKind kind)
{
    if (skill < 0 || skill >= kRecordSkills || map.empty())
        return;
    auto finished = DR_Read(g_game, kind);
    auto& maps = finished[static_cast<std::size_t>(skill)];
    if (std::find(maps.begin(), maps.end(), map) != maps.end())
        return;
    maps.push_back(map);
    std::string text;
    for (int s = 0; s < kRecordSkills; ++s)
        for (const std::string& m : finished[static_cast<std::size_t>(s)])
            text += std::to_string(s + 1) + " " + m + "\n";
    auto& files = platform::fileSystem();
    auto file = files.open(recordsFile(g_game, kind), platform::File::Mode::Write);
    const bool ok = file && file->write(text.data(), text.size()) == text.size();
    I_Printf("records: %s finished at skill %d%s%s\n", map.c_str(), skill + 1,
             kind == RecordKind::Hardcore ? " in a hardcore run" : "",
             ok ? "" : " (could not be kept)");
}

// A game's, gone with it (core/per_game.h).
PER_GAME_REMADE([] { std::string("GAME").swap(g_game); });

} // namespace engine
