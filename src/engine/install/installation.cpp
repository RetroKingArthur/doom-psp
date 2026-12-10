// SPDX-License-Identifier: GPL-2.0-or-later
#include "install/installation.h"

#include "game/m_misc.h"
#include "game/m_quickchat.h"
#include "net/net_connection.h"
#include "net/net_structs.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

namespace engine {

namespace {

// kDefaultIcons: four marines (the players' colours) and the three default
// bots' faces, PNG.
#include "install/default_icons.inc"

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

void Installation::created(const std::string& path)
{
    ++created_;
    I_Printf("install: created %s\n", path.c_str());
}

bool Installation::ensure(const std::string& path, const std::string& contents)
{
    ++checked_;
    auto& files = platform::fileSystem();
    const bool folder = !path.empty() && path.back() == '/';
    const std::string name = folder ? path.substr(0, path.size() - 1) : path;
    if (files.exists(name))
        return false;
    // (Can't write it, as from a read-only folder? Nothing lost: each is
    // read as its defaults when missing.)
    if (folder ? files.makeDirectory(name)
               : M_WriteFile(name.c_str(), contents.data(), static_cast<int>(contents.size())))
        created(path);
    return true;
}

void Installation::checkFiles()
{
    auto& files = platform::fileSystem();
    const std::string& save = files.saveDirectory();

    ensure(files.dataDirectory(), {});
    ensure(save, {});

    const std::string args = files.programDirectory() + "doomargs.txt";
    if (!ensure(args, argsTemplate())) {
        // An older build's file: the master server added (switched on, as
        // a new one has it). One switched off (behind a #) stays off.
        std::string text;
        if (auto file = files.open(args, platform::File::Mode::Read)) {
            text.resize(static_cast<std::size_t>(file->size()));
            if (!file->readExact(text.data(), text.size()))
                text.clear();
        }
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

    ensure(save + "quickchat.txt", M_QuickChatText());
    ensure(save + "bots.txt", defaultBots());
    ensure(save + "icons/", {});
    for (const DefaultIcon& icon : kDefaultIcons)
        ensure(save + "icons/" + icon.name,
               std::string(reinterpret_cast<const char*>(icon.data), icon.size));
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
