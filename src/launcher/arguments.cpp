// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/arguments.h"
#include "core/per_game.h"

#include "core/m_argv.h"
#include "game/m_misc.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "launcher/games/validation/validation.h"

#include <cstring>

namespace engine {

namespace {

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

std::string L_ArgsFile()
{
    return platform::fileSystem().programDirectory() + "doomargs.txt";
}

std::string L_ArgsTemplate()
{
    std::string text = "# DOOM for PSP: the arguments read at every start (the PSP has no command\n"
                       "# line). To use an option, remove the # before it; to stop using one, put\n"
                       "# a # before it (the rest of a line after a # is ignored). Arguments are\n"
                       "# separated by spaces or new lines, so names cannot hold spaces. Delete\n"
                       "# this file for a fresh one.\n";
    // The options the validation lists for it, under their headings.
    const char* section = nullptr;
    for (const Validation::Option& o : Validation::options()) {
        if (!o.section)
            continue;
        if (!section || std::strcmp(section, o.section) != 0) {
            section = o.section;
            text += std::string("\n# ") + section + ":\n";
        }
        text += option(o.example, o.about, o.on);
    }
    return text;
}

bool L_AddMasterServer()
{
    const std::string path = L_ArgsFile();
    std::string text;
    if (auto file = platform::fileSystem().open(path, platform::File::Mode::Read)) {
        text.resize(static_cast<std::size_t>(file->size()));
        if (!file->readExact(text.data(), text.size()))
            text.clear();
    }
    if (text.empty() || text.find("-masterserver") != std::string::npos)
        return false;
    if (text.back() != '\n')
        text += '\n';
    const Validation::Option& master = *Validation::option("-masterserver");
    text += "\n# Added by a newer DOOM for PSP (a # before it: no internet games):\n" +
            option(master.example, master.about, true);
    return M_WriteFile(path.c_str(), text.data(), static_cast<int>(text.size()));
}
//
// Arguments file
//
// The PSP cannot pass command-line arguments, so they are read from
// "doomargs.txt" in the program's folder (whitespace separated, the same
// syntax as a DOS response file; "#" begins a comment, to the end of its
// line). "@file" arguments are also honoured.
//
static void appendArgsFrom(const std::string& path, std::vector<std::string>& out)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return;
    std::string text(static_cast<size_t>(file->size()), '\0');
    file->readExact(text.data(), text.size());

    std::string token;
    bool comment = false;
    for (char c : text) {
        if (comment) {
            comment = c != '\n' && c != '\r';
            continue;
        }
        if (c == '#') {
            if (!token.empty())
                out.push_back(token);
            token.clear();
            comment = true;
        } else if (c <= ' ') {
            if (!token.empty())
                out.push_back(token);
            token.clear();
        } else
            token.push_back(c);
    }
    if (!token.empty())
        out.push_back(token);
    I_Printf("Read arguments from %s\n", path.c_str());
}

// The arguments in use (myargv points into them).
static std::vector<std::string> g_argStorage;
static std::vector<char*> g_argv;

static void ApplyArgs()
{
    g_argv.clear();
    for (std::string& arg : g_argStorage)
        g_argv.push_back(arg.data());
    g_argv.push_back(nullptr);
    M_SetArgs(static_cast<int>(g_argStorage.size()), g_argv.data());
}

// The command line's arguments (none on the PSP), then doomargs.txt's: an
// option found first is the one used (M_CheckParm), so one given at the
// command line overrides the file's (its -masterserver, which the file
// always has), and the file's override the launcher's (L_AddArguments).
void L_ReadArguments()
{
    std::vector<std::string> storage;
    storage.emplace_back(myargc > 0 ? myargv[0] : "doom");
    for (int i = 1; i < myargc; i++) {
        if (myargv[i][0] == '@')
            appendArgsFrom(&myargv[i][1], storage);
        else
            storage.emplace_back(myargv[i]);
    }
    appendArgsFrom(L_ArgsFile(), storage);
    // Each checked before any is used (out of range: brought into it; no
    // value: dropped).
    Validation().checkArguments(storage);
    g_argStorage = std::move(storage);
    ApplyArgs();
}

// Arguments added after start-up's own (the launcher's network game).
void L_AddArguments(const std::vector<std::string>& args)
{
    if (args.empty())
        return;
    g_argStorage.insert(g_argStorage.end(), args.begin(), args.end());
    ApplyArgs();
    // (The server joined, by name or address: not logged.)
    std::string line;
    for (std::size_t i = 0; i < args.size(); ++i)
        line += " " + (i > 0 && args[i - 1] == "-connect" ? std::string("(a server)") : args[i]);
    I_Printf("launcher: arguments:%s\n", line.c_str());
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_argStorage, g_argv);

} // namespace engine
