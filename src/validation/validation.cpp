// SPDX-License-Identifier: GPL-2.0-or-later
#include "validation/validation.h"

#include "install/installation.h"
#include "net/net_connection.h"
#include "net/net_structs.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace engine {

namespace {

using Value = Validation::Value;

constexpr const char* kGame = "The game, started without the launcher (files in WADS/)";
constexpr const char* kRules = "Rules";
constexpr const char* kNetwork = "Network (also when hosting or joining from the launcher)";
constexpr const char* kSound = "Sound";

// A whole number, or false.
bool number(const std::string& text, long& value)
{
    if (text.empty())
        return false;
    char* end = nullptr;
    value = std::strtol(text.c_str(), &end, 10);
    return end && *end == '\0';
}

bool isOption(const std::string& text)
{
    long n = 0;
    return text.size() > 1 && text[0] == '-' && !number(text, n);
}

} // namespace

const std::vector<Validation::Option>& Validation::options()
{
    static const std::vector<Option> list = [] {
        const std::string port = std::to_string(kNetDefaultPort);
        const std::string timeout = std::to_string(NetConnection::kTimeoutMs / 1000);
        // (Kept for the program's life: the examples' texts.)
        static const std::string master = std::string("-masterserver ") +
                                          Installation::kDefaultMasterServer;
        static const std::string portExample = "-port " + port;
        static const std::string timeoutExample = "-nettimeout " + timeout;
        return std::vector<Option>{
            // doomargs.txt's, in its order.
            {"-iwad", Value::Text, 0, 0, kGame, "-iwad DOOM2.WAD", "the game"},
            {"-file", Value::Files, 0, 0, kGame, "-file MYMOD.WAD", "mods (one or more)"},
            {"-deh", Value::Files, 0, 0, kGame, "-deh MYPATCH.DEH",
             "DEHACKED patches (one or more)"},
            {"-warp", Value::Numbers, 1, 99, kGame, "-warp 1",
             "the level to start at (DOOM, episodes: -warp 1 1)"},
            {"-skill", Value::Number, 1, 5, kGame, "-skill 3", "1 (easiest) to 5 (nightmare)"},
            {"-nomonsters", Value::None, 0, 0, kRules, "-nomonsters", "no monsters"},
            {"-fast", Value::None, 0, 0, kRules, "-fast", "fast monsters"},
            {"-respawn", Value::None, 0, 0, kRules, "-respawn", "monsters come back"},
            {"-turbo", Value::Number, 10, 400, kRules, "-turbo 200",
             "run faster: 10 to 400 (percent)"},
            {"-deathmatch", Value::None, 0, 0, kRules, "-deathmatch",
             "deathmatch (-altdeath: items come back)"},
            {"-timer", Value::Number, 0, 999, kRules, "-timer 10",
             "levels end after so many minutes"},
            {"-masterserver", Value::Text, 0, 0, kNetwork, master.c_str(),
             "the internet's list of games (a # before it: none)", true},
            {"-port", Value::Number, 1, 65535, kNetwork, portExample.c_str(),
             "the port this PSP hosts games on"},
            {"-nettimeout", Value::Number, 0, 3600, kNetwork, timeoutExample.c_str(),
             "seconds of silence before a player is dropped (0: never)"},
            {"-nosound", Value::None, 0, 0, kSound, "-nosound", "no sound or music"},

            // The others: not in doomargs.txt (the launcher passes most).
            {"-episode", Value::Number, 1, 9},
            {"-altdeath", Value::None},
            {"-avg", Value::None},
            {"-iddqd", Value::None},
            {"-idkfa", Value::None},
            {"-idclip", Value::None},
            {"-infiniteammo", Value::None},
            {"-host", Value::Number, 2, 4},
            {"-connect", Value::Text},
            {"-join", Value::None},
            {"-local", Value::None},
            {"-public", Value::None},
            {"-maxplayers", Value::Number, 2, 4},
            {"-wifi", Value::Number, 0, 10},
            {"-loadgame", Value::Number, 0, 5},
            {"-bot", Value::Bot},
            {"-botskill", Value::Number, 0, 4},
            {"-oldsync", Value::None},
            {"-extratics", Value::Number, 0, 9},
            {"-dup", Value::Number, 1, 9},
            {"-nomediaengine", Value::None},
            {"-config", Value::Text},
            {"-record", Value::Text},
            {"-playdemo", Value::Text},
            {"-timedemo", Value::Text},
            {"-maxdemo", Value::Number, 1, 65536},
            {"-precache", Value::None},
            {"-nogeocache", Value::None},
            {"-hardware", Value::None},
            {"-devparm", Value::None},
            {"-singletics", Value::None},
            {"-nodraw", Value::None},
            {"-autotest", Value::Text},
            {"-synclog", Value::Text},
            {"-dumpframe", Value::Number, 0, 1 << 30},
            {"-roundtrip", Value::Number, 0, 1 << 30},
            {"-geomhash", Value::None},
            {"-imagehash", Value::None},
            {"-cachedigest", Value::None},
            {"-blockmap", Value::None},
            {"-psp1000", Value::None},
            {"-reserve", Value::Number, 0, 65536},
        };
    }();
    return list;
}

const Validation::Option* Validation::option(const std::string& name)
{
    for (const Option& o : options())
        if (name == o.name)
            return &o;
    return nullptr;
}

void Validation::report(const std::string& what)
{
    ++wrong_;
    I_Printf("validation: %s\n", what.c_str());
}

int Validation::checkArguments(std::vector<std::string>& args)
{
    const int before = wrong_;
    // A number in [min, max]: brought into it (false: not a number).
    auto inRange = [this](std::string& text, const Option& o) {
        long n = 0;
        if (!number(text, n))
            return false;
        const long fixed = std::clamp<long>(n, o.min, o.max);
        if (fixed != n) {
            report(std::string(o.name) + " " + text + ": " + std::to_string(o.min) + " to " +
                   std::to_string(o.max) + ", " + std::to_string(fixed) + " used");
            text = std::to_string(fixed);
        }
        return true;
    };
    std::size_t i = 1;
    while (i < args.size()) {
        const std::string name = args[i];
        const Option* o = isOption(name) ? option(name) : nullptr;
        if (!o) {
            if (isOption(name))
                report(name + ": not an option of this game (left as it is)");
            ++i;
            continue;
        }
        // The values that follow it: what it takes of them.
        std::size_t next = i + 1;
        bool ok = true;
        switch (o->value) {
        case Value::None:
            break;
        case Value::Number:
            ok = next < args.size() && inRange(args[next], *o);
            next += ok ? 1 : 0;
            break;
        case Value::Text:
            ok = next < args.size() && !isOption(args[next]);
            next += ok ? 1 : 0;
            break;
        case Value::Files:
            while (next < args.size() && !isOption(args[next]))
                ++next;
            ok = next > i + 1;
            break;
        case Value::Numbers:
            ok = next < args.size() && inRange(args[next], *o);
            if (ok) {
                ++next;
                if (next < args.size() && !isOption(args[next])) {
                    long n = 0;
                    if (number(args[next], n))
                        inRange(args[next], *o), ++next;
                }
            }
            break;
        case Value::Bot: {
            // A slot, a name, then perhaps a skill and an icon.
            Option slot{"-bot", Value::Number, 2, 4};
            ok = next + 1 < args.size() && inRange(args[next], slot) &&
                 !isOption(args[next + 1]);
            if (ok) {
                next += 2;
                long n = 0;
                if (next < args.size() && number(args[next], n)) {
                    Option skill{"-bot", Value::Number, 0, 4};
                    inRange(args[next], skill);
                    ++next;
                    if (next < args.size() && !isOption(args[next]))
                        ++next;
                }
            }
            break;
        }
        }
        if (!ok) {
            // Without its value it would take the next option's word, or
            // read past the arguments: dropped, with what it took.
            report(name + ": " + (next < args.size() ? "\"" + args[next] + "\" is not its value"
                                                      : std::string("no value")) +
                   " (dropped)");
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                       args.begin() + static_cast<std::ptrdiff_t>(i + 1));
            continue;
        }
        i = next;
    }
    const int found = wrong_ - before;
    I_Printf("validation: %d arguments checked, %d wrong\n", static_cast<int>(args.size()) - 1,
             found);
    return found;
}

} // namespace engine
