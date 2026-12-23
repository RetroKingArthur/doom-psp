// SPDX-License-Identifier: GPL-2.0-or-later
//
// Where the game's own files are, on top of the platform's folders: asked
// here, never put together elsewhere. (The launcher's: its installation,
// launcher/install, which also makes what is missing.)
//
#pragma once

#include <string>

namespace engine {

// Folders end with '/'.
struct GameFiles
{
    static std::string settingsFile();      // default.cfg (-config: another)
    static std::string quickChatFile();     // quickchat.txt
    static std::string playerIdFile();      // player.id: this player's ID
    static std::string playersFolder();     // players/: icons met online
    static std::string cacheFolder();       // CACHE/: what loading prepared
    static std::string recordsFolder();     // RECORDS/: levels finished
    static std::string gameOptionsFolder(); // OPTIONS/: each game's own options

    // quickchat.txt as first written: Doom's own messages.
    static const char* defaultQuickChat();
};

} // namespace engine
