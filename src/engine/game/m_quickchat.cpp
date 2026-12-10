// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_quickchat.h"

#include "game/d_player.h"
#include "game/m_misc.h"
#include "platform/Platform.h"

namespace engine {

namespace {

std::vector<std::string> g_lists[2];
bool g_read = false;

std::string path()
{
    return platform::fileSystem().saveDirectory() + "quickchat.txt";
}

void read()
{
    if (g_read)
        return;
    g_read = true;
    std::string text;
    if (auto file = platform::fileSystem().open(path(), platform::File::Mode::Read);
        file && file->size() <= (64 << 10)) {
        text.resize(static_cast<std::size_t>(file->size()));
        if (!file->readExact(text.data(), text.size()))
            text.clear();
    }
    if (text.empty()) {
        // Doom's own: the friendly ones for co-op, the taunts for deathmatch.
        g_lists[0] = {"I'M READY TO KICK BUTT!",
                      "I'M OK.",
                      "I'M NOT LOOKING TOO GOOD!",
                      "HELP!",
                      "COME HERE!",
                      "I'LL TAKE CARE OF IT.",
                      "YES",
                      "NO"};
        g_lists[1] = {"YOU SUCK!", "NEXT TIME, SCUMBAG...", "COME HERE!", "HELP!", "YES", "NO"};
        return;
    }
    int list = 0;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = D_CleanName(text.substr(start, end - start), 64);
        start = end + 1;
        if (line == "[CO-OP]")
            list = 0;
        else if (line == "[DEATHMATCH]")
            list = 1;
        else if (!line.empty() && g_lists[list].size() < kQuickChatMessages)
            g_lists[list].push_back(line.substr(0, kQuickChatLength));
    }
}

} // namespace

std::vector<std::string>& M_QuickChat(bool deathmatch)
{
    read();
    return g_lists[deathmatch ? 1 : 0];
}

std::string M_QuickChatText()
{
    read();
    std::string text;
    for (int list = 0; list < 2; ++list) {
        text += list ? "[DEATHMATCH]\n" : "[CO-OP]\n";
        for (const std::string& message : g_lists[list])
            text += message + "\n";
    }
    return text;
}

void M_SaveQuickChat()
{
    const std::string text = M_QuickChatText();
    M_WriteFile(path().c_str(), text.data(), static_cast<int>(text.size()));
}

} // namespace engine
