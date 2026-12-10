// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/model/bots.h"

#include "core/m_argv.h"
#include "game/d_player.h"
#include "game/m_misc.h"
#include "launcher/install/installation.h"
#include "launcher/model/text.h"
#include "platform/Platform.h"

#include <algorithm>
#include <strings.h>

namespace engine::launcher {

BotList BotList::read()
{
    // (None: the installation's three, as it writes them; a start writes
    // bots.txt, but a read-only folder keeps none.)
    BotList list;
    const std::string text = platform::fileSystem().exists(Installation::botsFile())
                                 ? readSmallText(Installation::botsFile())
                                 : std::string(Installation::defaultBots());
    std::size_t start = 0;
    while (start < text.size() && list.size() < kMaxBots) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::vector<std::string> fields;
        std::size_t from = start;
        while (true) {
            const std::size_t tab = text.find('\t', from);
            if (tab == std::string::npos || tab >= end) {
                fields.push_back(trimmed(text.substr(from, end - from)));
                break;
            }
            fields.push_back(trimmed(text.substr(from, tab - from)));
            from = tab + 1;
        }
        BotProfile bot;
        bot.name = D_CleanName(fields[0]);
        int skill = 2;
        if (fields.size() > 1 && M_ParseInt(fields[1].c_str(), skill))
            bot.skill = std::clamp(skill, 0, 4);
        if (fields.size() > 2)
            bot.icon = fields[2];
        const bool taken = std::any_of(list.begin(), list.end(), [&](const BotProfile& b) {
            return strcasecmp(b.name.c_str(), bot.name.c_str()) == 0;
        });
        if (!bot.name.empty() && !taken)
            list.push_back(bot);
        start = end + 1;
    }
    return list;
}

void BotList::save() const
{
    std::string text;
    for (const BotProfile& bot : *this)
        text += bot.name + "\t" + std::to_string(bot.skill) + "\t" + bot.icon + "\n";
    const std::string path = Installation::botsFile();
    M_WriteFile(path.c_str(), text.data(), static_cast<int>(text.size()));
}

std::string BotList::newName() const
{
    auto taken = [this](const std::string& name) {
        return std::any_of(begin(), end(), [&](const BotProfile& b) {
            return strcasecmp(b.name.c_str(), name.c_str()) == 0;
        });
    };
    static const char* const kNames[] = {"BLAZE", "HAWK",  "VIPER", "RAVEN", "GHOST", "TITAN",
                                         "FANG",  "NOVA",  "BLADE", "STORM", "WOLF",  "REAPER",
                                         "COBRA", "SPIKE", "ONYX",  "HUNTER"};
    for (const char* name : kNames)
        if (!taken(name))
            return name;
    for (int n = 1;; ++n)
        if (!taken("BOT " + std::to_string(n)))
            return "BOT " + std::to_string(n);
}

} // namespace engine::launcher
