// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/model/my_games.h"

#include "game/m_misc.h"
#include "launcher/games/install/installation.h"
#include "launcher/games/model/text.h"

#include <algorithm>
#include <cctype>

namespace engine::launcher {

namespace {
constexpr char kPrefix[] = "MY";
} // namespace

void MyGames::load()
{
    clear();
    for (const std::vector<std::string>& f :
         tabbedLines(readSmallText(Installation::myGamesFile())))
        if (f.size() >= 4 && isMine(f[0]) && !f[1].empty() && !f[2].empty() && !find(f[0]))
            push_back({f[0], f[1], f[2], f[3].empty() ? f[1] : f[3], f.size() > 4 ? f[4] : ""});
}

void MyGames::save() const
{
    std::string text;
    for (const MyGame& g : *this)
        text += g.key + "\t" + g.name + "\t" + g.game + "\t" + g.label + "\t" + g.background + "\n";
    const std::string path = Installation::myGamesFile();
    M_WriteFile(path.c_str(), text.data(), static_cast<int>(text.size()));
}

bool MyGames::isMine(const std::string& key)
{
    return key.size() > 2 && key.compare(0, 2, kPrefix) == 0 &&
           std::all_of(key.begin() + 2, key.end(),
                       [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
}

const MyGame* MyGames::find(const std::string& key) const
{
    const auto found = std::find_if(begin(), end(), [&](const MyGame& g) { return g.key == key; });
    return found == end() ? nullptr : &*found;
}

std::string MyGames::newKey() const
{
    for (int n = 1;; ++n)
        if (const std::string key = kPrefix + std::to_string(n); !find(key))
            return key;
}

} // namespace engine::launcher
