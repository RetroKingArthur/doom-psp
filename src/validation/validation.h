// SPDX-License-Identifier: GPL-2.0-or-later
//
// Validation: every value the game starts with, checked before it is used.
// Not part of the engine (src/validation, beside src/engine); the start-up
// runs it after the installation, before the launcher's screens and the
// game.
//
// - The arguments (the command line's, then doomargs.txt's): each option
//   the game knows has its rules here (what follows it, a number's range).
//   A number out of range is brought into it, an option without its value
//   dropped, an unknown option reported (kept: tools may pass their own).
// - The settings (default.cfg): each has its range here; one out of it
//   (edited by hand, another port's) is brought into it, or to its default
//   when it has only some values.
// Each change is logged ("validation: ..."): what was wrong, what is used.
//
// The options' table is also doomargs.txt's: launcher/arguments writes the
// file from the options listed here (their section, example and words), so
// the file and the rules cannot differ.
//
#pragma once

#include <string>
#include <vector>

namespace engine {

class Validation
{
public:
    // Chocolate Doom's master server, which lists the internet's public
    // games: -masterserver's default (doomargs.txt has it switched on).
    static constexpr const char* kDefaultMasterServer = "master.chocolate-doom.org:2342";

    // What follows an option.
    enum class Value
    {
        None,    // a switch: -nomonsters
        Number,  // one number, in [min, max]: -skill 4
        Text,    // one word (a name, an address, a file): -iwad DOOM2.WAD
        Files,   // one word or more: -file A.WAD B.WAD
        Numbers, // one or two numbers, each in [min, max]: -warp 1 3
        Bot,     // a slot (2-4), a name, then perhaps a skill (0-4) and an icon
    };

    struct Option
    {
        const char* name;
        Value value;
        int min = 0, max = 0; // a number's
        // doomargs.txt: its heading, the option as written there, and what
        // it does (no heading: not written there; for tools and tests).
        const char* section = nullptr;
        const char* example = nullptr;
        const char* about = nullptr;
        bool on = false; // written switched on (no # before it)
    };

    // Every option the game reads, in doomargs.txt's order.
    static const std::vector<Option>& options();
    // The option of that name, or null.
    static const Option* option(const std::string& name);

    // Checks the arguments (args[0]: the program), fixing what it can in
    // place. Returns how many were wrong.
    int checkArguments(std::vector<std::string>& args);
    // Checks the settings as loaded (M_LoadDefaults), fixing each out of
    // its range. Returns how many were wrong.
    int checkSettings();

private:
    void report(const std::string& what);
    int wrong_ = 0;
};

} // namespace engine
