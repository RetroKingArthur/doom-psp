// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_demos.h"

#include "game/d_cache.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace engine {

namespace {

constexpr int kVersion = 109; // 1.9's (g_demo)
constexpr int kHeader = 13;   // version, skill, episode, map, 4 options, player, 4 players
constexpr int kMaxDemos = 9999;

// DEMOnnnn.LMP: its number, else 0. (A loose lump's name is at most 8
// letters, as -playdemo loads it.)
int numberOf(const std::string& file)
{
    std::string upper;
    for (const char c : file)
        upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (upper.size() != 12 || upper.compare(0, 4, "DEMO") != 0 || upper.compare(8, 4, ".LMP") != 0)
        return 0;
    int number = 0;
    for (std::size_t i = 4; i < 8; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(upper[i])))
            return 0;
        number = number * 10 + (upper[i] - '0');
    }
    return number;
}

} // namespace

std::string DD_Folder(const std::string& game)
{
    return platform::fileSystem().saveDirectory() + "DEMOS/" + DC_GameFolder(game) + "/";
}

std::vector<DemoFile> DD_List(const std::string& game)
{
    auto& files = platform::fileSystem();
    const std::string folder = DD_Folder(game);
    std::vector<std::pair<int, DemoFile>> found;
    for (const std::string& file : files.list(folder)) {
        const int number = numberOf(file);
        if (number <= 0)
            continue;
        DemoFile demo;
        demo.path = folder + file;
        demo.name = file.substr(0, 8);
        for (char& c : demo.name)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (auto in = files.open(demo.path, platform::File::Mode::Read)) {
            unsigned char header[kHeader] = {};
            const std::int64_t size = in->size();
            if (size > kHeader && in->readExact(header, sizeof header) && header[0] == kVersion) {
                int players = 0;
                for (int i = 9; i < kHeader; ++i)
                    players += header[i] ? 1 : 0;
                demo.skill = header[1] + 1;
                demo.episode = header[2];
                demo.map = header[3];
                // (Each tic: 4 bytes a player; the end marker last.)
                demo.tics = static_cast<int>((size - kHeader - 1) / (4 * std::max(players, 1)));
            }
        }
        found.emplace_back(number, demo);
    }
    std::sort(found.begin(), found.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<DemoFile> demos;
    demos.reserve(found.size());
    for (auto& [number, demo] : found)
        demos.push_back(std::move(demo));
    return demos;
}

std::string DD_NextPath(const std::string& game)
{
    auto& files = platform::fileSystem();
    files.makeDirectory(files.saveDirectory() + "DEMOS/");
    const std::string folder = DD_Folder(game);
    files.makeDirectory(folder);
    int highest = 0;
    for (const std::string& file : files.list(folder))
        highest = std::max(highest, numberOf(file));
    if (highest >= kMaxDemos)
        return "";
    char name[16];
    std::snprintf(name, sizeof name, "DEMO%04d", highest + 1);
    return folder + name;
}

} // namespace engine
