// SPDX-License-Identifier: GPL-2.0-or-later
//
// The installation: what the game keeps on the storage, above the
// platform's file system (which only gives the folders and does the file
// operations). Not part of the engine (src/install, beside src/engine): the
// engine's start-up runs it. It knows
// - where each of the game's files and folders is (the rest of the game asks
//   it, never building those paths itself);
// - their defaults: every file and folder a start needs, written from them
//   when missing, so a deleted one comes back and a newer build's additions
//   appear in an older install;
// - older installs: files moved from where earlier versions kept them, and
//   what they left behind removed.
// Checked at every start (D_DoomMain: checkFiles, then checkSettings), each
// change logged ("install: ..."). Adding a file: its path below and its
// entry in checkFiles (tools/freshtest.sh then checks it too: it deletes
// each file the first start created and expects it back).
//
// The defaults live here, not in the code that uses them: the network
// layer, for one, knows no master server; it uses the one doomargs.txt
// gives (-masterserver), written there by checkFiles.
//
#pragma once

#include <functional>
#include <string>

namespace engine {

class Installation
{
public:
    // Chocolate Doom's master server, which lists the internet's public
    // games: doomargs.txt's -masterserver as first written.
    static constexpr const char* kDefaultMasterServer = "master.chocolate-doom.org:2342";

    // Where things are. Folders end with '/'.
    static std::string argsFile();      // doomargs.txt, beside the program
    static std::string settingsFile();  // default.cfg (-config: another)
    static std::string serversFile();   // servers.txt: ONLINE's saved servers
    static std::string botsFile();      // bots.txt: CUSTOMIZATION: BOTS
    static std::string quickChatFile(); // quickchat.txt
    static std::string playerIdFile();  // player.id: this player's ID
    static std::string iconsFolder();   // icons/: the player's own PNGs
    static std::string playersFolder(); // players/: icons met online
    static std::string cacheFolder();   // CACHE/: what loading prepared
    static std::string recordsFolder(); // RECORDS/: levels finished

    // Before the arguments are read: older installs moved, the folders,
    // doomargs.txt (with a -masterserver line: one switched on, or off
    // behind a #, kept as it is; none at all, as from an older build:
    // added), and the other files a start needs.
    void checkFiles();
    // After the settings are loaded: default.cfg, written if missing, and
    // completed with the settings a newer build added (the player's values
    // kept). Then the log's summary.
    void checkSettings();

    // The defaults of the files as first written.
    static std::string argsTemplate();     // every option; all but the master off (#)
    static const char* defaultBots();      // the launcher's three bots
    static const char* defaultQuickChat(); // Doom's own messages

private:
    // A missing file (or folder, its path ending in '/') written from its
    // contents (asked only then); true if it was missing.
    bool ensure(const std::string& path, const std::function<std::string()>& contents = {});
    void created(const std::string& path);
    // Older versions' files (beside the program, or in PSP/SAVEDATA) moved
    // here, once; what they left behind removed.
    void upgrade();
    bool move(const std::string& from, const std::string& to);

    int checked_ = 0;
    int created_ = 0;
};

} // namespace engine
