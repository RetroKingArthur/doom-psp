// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/arguments.h"

#include "core/m_argv.h"
#include "install/installation.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "validation/validation.h"

namespace engine {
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
    appendArgsFrom(Installation::argsFile(), storage);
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
    std::string line;
    for (const std::string& arg : args)
        line += " " + arg;
    I_Printf("launcher: arguments:%s\n", line.c_str());
}

} // namespace engine
