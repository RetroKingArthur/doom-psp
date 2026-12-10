// SPDX-License-Identifier: GPL-2.0-or-later
//
// The installation: every file and folder the game provides for the player
// to see and edit, each with the default contents the game writes when it
// is missing. Checked at every start, so a deleted file comes back and a
// newer build's additions appear in an older install. Adding one: an entry
// in Installation::checkFiles (tools/freshtest.sh then checks it too: it
// deletes each file the first start created and expects it back).
//
// A module of its own, apart from the game: the game calls it at start-up
// (D_DoomMain: checkFiles, then checkSettings) and knows nothing of the
// files it keeps; the launcher only takes its default bots from it.
//
// The defaults themselves live here, not in the code that uses them: the
// network layer, for one, knows no master server; it uses the one
// doomargs.txt gives (-masterserver), written there by checkFiles.
//
#pragma once

#include <string>

namespace engine {

class Installation
{
public:
    // Chocolate Doom's master server, which lists the internet's public
    // games: doomargs.txt's -masterserver as first written.
    static constexpr const char* kDefaultMasterServer = "master.chocolate-doom.org:2342";

    // Before the arguments are read: the folders, doomargs.txt (with a
    // -masterserver line: one switched on, or off behind a #, kept as it
    // is; none at all, as from an older build: added), and the files of
    // the launcher's customization (bots, quick chat, icons).
    void checkFiles();
    // After the settings are loaded: default.cfg, written if missing, and
    // completed with the settings a newer build added (the player's values
    // kept). Then the log's summary.
    void checkSettings();

    // doomargs.txt as first written: every option a player may want, with
    // the defaults in use without it; all but the master server switched
    // off (#).
    static std::string argsTemplate();
    // bots.txt as first written: the launcher's three bots.
    static const char* defaultBots();

private:
    // Writes a missing file (or folder, its path ending in "/"); true if it
    // was missing.
    bool ensure(const std::string& path, const std::string& contents);
    void created(const std::string& path);

    int checked_ = 0;
    int created_ = 0;
};

} // namespace engine
