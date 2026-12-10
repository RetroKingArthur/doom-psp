// SPDX-License-Identifier: GPL-2.0-or-later
#include "install/installation.h"

#include "game/d_player.h"
#include "game/m_misc.h"
#include "net/net_connection.h"
#include "net/net_structs.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <cstring>
#include <vector>

namespace engine {

namespace {

// kDefaultIcons: four marines (the players' colours) and the three default
// bots' faces, PNG.
#include "install/default_icons.inc"

platform::FileSystem& files()
{
    return platform::fileSystem();
}

std::string readAll(const std::string& path)
{
    std::string text;
    if (auto file = files().open(path, platform::File::Mode::Read)) {
        text.resize(static_cast<std::size_t>(file->size()));
        if (!file->readExact(text.data(), text.size()))
            text.clear();
    }
    return text;
}

// One option of doomargs.txt: "# option" (switched off) or "option", then
// what it does from the 32nd column (the next line when the option is
// longer).
std::string option(const std::string& text, const char* does, bool on = false)
{
    std::string line = (on ? "" : "# ") + text;
    line += line.size() < 31 ? std::string(31 - line.size(), ' ') : "\n#" + std::string(30, ' ');
    return line + does + "\n";
}

} // namespace

// --- Where things are ----------------------------------------------------------------

std::string Installation::argsFile()
{
    return files().programDirectory() + "doomargs.txt";
}

std::string Installation::settingsFile()
{
    return files().saveDirectory() + "default.cfg";
}

std::string Installation::serversFile()
{
    return files().saveDirectory() + "servers.txt";
}

std::string Installation::botsFile()
{
    return files().saveDirectory() + "bots.txt";
}

std::string Installation::quickChatFile()
{
    return files().saveDirectory() + "quickchat.txt";
}

std::string Installation::playerIdFile()
{
    return files().saveDirectory() + "player.id";
}

std::string Installation::iconsFolder()
{
    return files().saveDirectory() + "icons/";
}

std::string Installation::playersFolder()
{
    return files().saveDirectory() + "players/";
}

std::string Installation::cacheFolder()
{
    return files().saveDirectory() + "CACHE/";
}

std::string Installation::recordsFolder()
{
    return files().saveDirectory() + "RECORDS/";
}

// --- The defaults --------------------------------------------------------------------

std::string Installation::argsTemplate()
{
    return "# DOOM for PSP: the arguments read at every start (the PSP has no command\n"
           "# line). To use an option, remove the # before it; to stop using one, put\n"
           "# a # before it (the rest of a line after a # is ignored). Arguments are\n"
           "# separated by spaces or new lines, so names cannot hold spaces. Delete\n"
           "# this file for a fresh one.\n"
           "\n"
           "# The game, started without the launcher (files in WADS/):\n" +
           option("-iwad DOOM2.WAD", "the game") + option("-file MYMOD.WAD", "mods (one or more)") +
           option("-deh MYPATCH.DEH", "DEHACKED patches (one or more)") +
           option("-warp 1", "the level to start at (DOOM, episodes: -warp 1 1)") +
           option("-skill 3", "1 (easiest) to 5 (nightmare)") +
           "\n"
           "# Rules:\n" +
           option("-nomonsters", "no monsters") + option("-fast", "fast monsters") +
           option("-respawn", "monsters come back") +
           option("-turbo 200", "run faster: 10 to 400 (percent)") +
           option("-deathmatch", "deathmatch (-altdeath: items come back)") +
           option("-timer 10", "levels end after so many minutes") +
           "\n"
           "# Network (also when hosting or joining from the launcher):\n" +
           option(std::string("-masterserver ") + kDefaultMasterServer,
                  "the internet's list of games (a # before it: none)", true) +
           option("-port " + std::to_string(kNetDefaultPort), "the port this PSP hosts games on") +
           option("-nettimeout " + std::to_string(NetConnection::kTimeoutMs / 1000),
                  "seconds of silence before a player is dropped (0: never)") +
           "\n"
           "# Sound:\n" +
           option("-nosound", "no sound or music");
}

const char* Installation::defaultBots()
{
    return "BLAZE\t2\ticons/BLAZE.PNG\n"
           "HAWK\t2\ticons/HAWK.PNG\n"
           "VIPER\t2\ticons/VIPER.PNG\n";
}

const char* Installation::defaultQuickChat()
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

// --- The checks ----------------------------------------------------------------------

void Installation::created(const std::string& path)
{
    ++created_;
    I_Printf("install: created %s\n", path.c_str());
}

bool Installation::ensure(const std::string& path, const std::function<std::string()>& contents)
{
    ++checked_;
    const bool folder = !path.empty() && path.back() == '/';
    const std::string name = folder ? path.substr(0, path.size() - 1) : path;
    if (files().exists(name))
        return false;
    // (Can't write it, as from a read-only folder? Nothing lost: each is
    // read as its defaults when missing.)
    bool made = false;
    if (folder) {
        made = files().makeDirectory(name);
    } else {
        const std::string text = contents ? contents() : std::string();
        made = M_WriteFile(name.c_str(), text.data(), static_cast<int>(text.size()));
    }
    if (made)
        created(path);
    return true;
}

bool Installation::move(const std::string& from, const std::string& to)
{
    // Copied, then the original removed once the copy is whole (a rename
    // cannot cross folders on the Memory Stick).
    const std::string text = readAll(from);
    auto out = files().open(to, platform::File::Mode::Write);
    if (!out || out->write(text.data(), text.size()) != text.size())
        return false;
    out.reset();
    return files().remove(from);
}

void Installation::upgrade()
{
    const std::string& save = files().saveDirectory();
    for (const std::string& from : files().formerSaveDirectories()) {
        // Once: when the folder now used has no settings yet and the old
        // one has.
        if (from == save || files().exists(settingsFile()) || !files().exists(from + "default.cfg"))
            continue;
        I_Printf("install: moving an older version's files from %s\n", from.c_str());
        static const char* const kFiles[] = {"default.cfg", "servers.txt",   "quickchat.txt",
                                             "player.id",   "addresses.txt", "launch.txt",
                                             "playing.txt", "scan.cache",    "bots.txt"};
        for (const char* name : kFiles)
            if (files().exists(from + name) && move(from + name, save + name))
                I_Printf("install: moved %s%s\n", from.c_str(), name);
        // The folders' files: the players' icons, and the player's own PNGs.
        for (const char* folder : {"players/", "icons/"}) {
            const std::vector<std::string> names = files().list(from + folder);
            if (names.empty())
                continue;
            files().makeDirectory(save + std::string(folder, std::strlen(folder) - 1));
            bool all = true;
            for (const std::string& name : names)
                if (name.back() != '/')
                    all = move(from + folder + name, save + folder + name) && all;
            if (all)
                files().remove(from + std::string(folder, std::strlen(folder) - 1));
            I_Printf("install: moved %s%s\n", from.c_str(), folder);
        }
    }
    // (Before the cache's one store, the geometry had a folder of its own.)
    const std::string old = save + "GEOMETRY/";
    const std::vector<std::string> left = files().list(old);
    for (const std::string& f : left)
        files().remove(old + f);
    if (!left.empty() || files().exists(save + "GEOMETRY")) {
        files().remove(save + "GEOMETRY");
        I_Printf("install: removed %s\n", old.c_str());
    }
}

void Installation::checkFiles()
{
    // The folders first: the older install's files are moved into them.
    ensure(files().dataDirectory());
    ensure(files().saveDirectory());
    upgrade();

    const std::string args = argsFile();
    if (!ensure(args, argsTemplate)) {
        // An older build's file: the master server added (switched on, as
        // a new one has it). One switched off (behind a #) stays off.
        std::string text = readAll(args);
        if (!text.empty() && text.find("-masterserver") == std::string::npos) {
            if (text.back() != '\n')
                text += '\n';
            text += "\n# Added by a newer DOOM for PSP (a # before it: no internet games):\n" +
                    option(std::string("-masterserver ") + kDefaultMasterServer,
                           "the internet's list of games", true);
            if (M_WriteFile(args.c_str(), text.data(), static_cast<int>(text.size()))) {
                ++created_;
                I_Printf("install: added -masterserver to %s\n", args.c_str());
            }
        }
    }

    // The servers saved: none, or the addresses an older version kept
    // (addresses.txt: one a line, each its own name, as servers.txt reads).
    ensure(serversFile(), [] { return readAll(files().saveDirectory() + "addresses.txt"); });
    ensure(quickChatFile(), [] { return std::string(defaultQuickChat()); });
    ensure(botsFile(), [] { return std::string(defaultBots()); });
    ensure(playerIdFile(), [] { return D_PlayerIdText(); });
    ensure(iconsFolder());
    for (const DefaultIcon& icon : kDefaultIcons)
        ensure(iconsFolder() + icon.name, [&icon] {
            return std::string(reinterpret_cast<const char*>(icon.data), icon.size);
        });
    ensure(playersFolder());
    ensure(cacheFolder());
    ensure(recordsFolder());
}

void Installation::checkSettings()
{
    ++checked_;
    const std::string& path = M_DefaultsFile();
    if (!M_DefaultsFound()) {
        M_SaveDefaults();
        created(path);
    } else if (const int missing = M_DefaultsMissing(); missing > 0) {
        M_SaveDefaults();
        ++created_;
        I_Printf("install: added %i settings to %s\n", missing, path.c_str());
    }
    I_Printf("install: %i files checked, %i created or completed\n", checked_, created_);
}

} // namespace engine
