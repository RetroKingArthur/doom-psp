// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_files.h"

#include "platform/Platform.h"

namespace engine {

std::string GameFiles::settingsFile()
{
    return platform::fileSystem().saveDirectory() + "default.cfg";
}

std::string GameFiles::quickChatFile()
{
    return platform::fileSystem().saveDirectory() + "quickchat.txt";
}

std::string GameFiles::playerIdFile()
{
    return platform::fileSystem().saveDirectory() + "player.id";
}

std::string GameFiles::playersFolder()
{
    return platform::fileSystem().saveDirectory() + "players/";
}

std::string GameFiles::cacheFolder()
{
    return platform::fileSystem().saveDirectory() + "CACHE/";
}

std::string GameFiles::recordsFolder()
{
    return platform::fileSystem().saveDirectory() + "RECORDS/";
}

std::string GameFiles::gameOptionsFolder()
{
    return platform::fileSystem().saveDirectory() + "OPTIONS/";
}

const char* GameFiles::defaultQuickChat()
{
    // Doom's own: the friendly ones for co-op, the taunts for deathmatch.
    return "[CO-OP]\n"
           "I'M READY TO KICK BUTT!\n"
           "I'M OK.\n"
           "I'M NOT LOOKING TOO GOOD!\n"
           "HELP!\n"
           "COME HERE!\n"
           "I'LL TAKE CARE OF IT.\n"
           "YES\n"
           "NO\n"
           "[DEATHMATCH]\n"
           "YOU SUCK!\n"
           "NEXT TIME, SCUMBAG...\n"
           "COME HERE!\n"
           "HELP!\n"
           "YES\n"
           "NO\n";
}

} // namespace engine
