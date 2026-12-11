// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/model/mods.h"

#include "game/m_misc.h"
#include "launcher/install/installation.h"
#include "launcher/model/text.h"

#include <algorithm>
#include <cstring>

namespace engine::launcher {

namespace {
constexpr char kMaps[] = "maps="; // (a pack's key in a game's line)
} // namespace

void ModChoices::load()
{
    on_.clear();
    maps_.clear();
    const std::string text = readSmallText(Installation::modsFile());
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::vector<std::string> fields;
        for (std::size_t from = start; from <= end;) {
            std::size_t tab = text.find('\t', from);
            if (tab == std::string::npos || tab > end)
                tab = end;
            fields.push_back(trimmed(text.substr(from, tab - from)));
            from = tab + 1;
        }
        start = end + 1;
        if (fields.empty() || fields[0].empty())
            continue;
        std::vector<std::string>& mods = on_[fields[0]];
        for (std::size_t i = 1; i < fields.size(); ++i) {
            if (fields[i].rfind(kMaps, 0) == 0)
                maps_[fields[0]] = fields[i].substr(std::strlen(kMaps));
            else if (!fields[i].empty() &&
                     std::find(mods.begin(), mods.end(), fields[i]) == mods.end())
                mods.push_back(fields[i]);
        }
    }
}

void ModChoices::save() const
{
    std::string text;
    for (const auto& [game, mods] : on_) {
        text += game;
        if (const std::string chosen = maps(game); !chosen.empty())
            text += "\t" + std::string(kMaps) + chosen;
        for (const std::string& mod : mods)
            text += "\t" + mod;
        text += "\n";
    }
    const std::string path = Installation::modsFile();
    M_WriteFile(path.c_str(), text.data(), static_cast<int>(text.size()));
}

const std::vector<std::string>& ModChoices::of(const std::string& game) const
{
    static const std::vector<std::string> kNone;
    const auto found = on_.find(game);
    return found == on_.end() ? kNone : found->second;
}

bool ModChoices::isOn(const std::string& game, const std::string& mod) const
{
    const std::vector<std::string>& mods = of(game);
    return std::find(mods.begin(), mods.end(), mod) != mods.end();
}

void ModChoices::set(const std::string& game, const std::string& mod, bool on)
{
    // (A game with none on keeps its line: a choice made, which a mod's
    // earlier game, mods.txt not knowing it yet, would not.)
    std::vector<std::string>& mods = on_[game];
    mods.erase(std::remove(mods.begin(), mods.end(), mod), mods.end());
    if (on)
        mods.push_back(mod);
}

std::string ModChoices::maps(const std::string& game) const
{
    const auto found = maps_.find(game);
    return found == maps_.end() ? std::string() : found->second;
}

void ModChoices::setMaps(const std::string& game, const std::string& maps)
{
    on_[game]; // (its line: a choice made)
    maps_[game] = maps;
}

} // namespace engine::launcher
