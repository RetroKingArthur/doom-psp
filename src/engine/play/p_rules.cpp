// SPDX-License-Identifier: GPL-2.0-or-later
#include "play/p_rules.h"

#include "core/per_game.h"
#include "game/d_deh.h"
#include "sys/i_system.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace engine {

namespace rules_internal {
Rules g_rules;
} // namespace rules_internal

using rules_internal::g_rules;

namespace {

// A text lump (the last loaded of its name); "" if there is none.
std::string lumpText(const char* name)
{
    const int lump = W_CheckNumForName(name);
    if (lump < 0)
        return {};
    std::string text(static_cast<std::size_t>(W_LumpLength(lump)), '\0');
    W_ReadLump(lump, text.data());
    return text;
}

} // namespace

void P_DecideGameRules()
{
    // COMPLVL: the rules a WAD was made for, by name.
    std::string level = lumpText("COMPLVL");
    std::transform(level.begin(), level.end(), level.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto says = [&level](const char* name) { return level.find(name) != std::string::npos; };
    const bool hasOptions = W_CheckNumForName("OPTIONS") >= 0;

    g_rules = {};
    g_rules.mbf21 = DEH_DeclaresMbf21() || says("mbf21") || says("id24");
    g_rules.mbf = g_rules.mbf21 || says("mbf") || DEH_UsesMbfFlags() || hasOptions;
    if (g_rules.mbf21)
        I_Printf("MBF21: the game is played by MBF21's rules\n");
    if (!g_rules.mbf)
        return;
    // The version's behaviour (MBF21's or MBF's), then the WAD's.
    g_rules.options.compPursuit = g_rules.mbf21;
    const std::string options = lumpText("OPTIONS");
    P_ReadMbfOptions(options.data(), options.size(), g_rules.options);
    I_Printf("MBF: friendly monsters, bouncing and touchy things act (%s rules)\n",
             g_rules.mbf21 ? "MBF21" : "MBF");
}

void P_DecideLevelRules(bool usesBoom)
{
    g_rules.boom = usesBoom || g_rules.mbf21;
}

bool P_PlaysVersion(GameVersion version)
{
    return !g_rules.mbf && !g_rules.boom && D_GameVersion() == version;
}

void P_ReadMbfOptions(const char* text, std::size_t length, MbfOptions& options)
{
    std::size_t pos = 0;
    while (pos < length) {
        std::size_t end = pos;
        while (end < length && text[end] != '\n')
            ++end;
        std::string line(text + pos, end - pos);
        pos = end + 1;
        if (const std::size_t hash = line.find('#'); hash != std::string::npos)
            line.erase(hash);
        // "name value"
        std::size_t a = line.find_first_not_of(" \t\r");
        if (a == std::string::npos)
            continue;
        const std::size_t b = line.find_first_of(" \t", a);
        if (b == std::string::npos)
            continue;
        const std::string key = line.substr(a, b - a);
        char* endp = nullptr;
        const long parsed = std::strtol(line.c_str() + b, &endp, 10);
        if (endp == line.c_str() + b)
            continue;
        const auto value = static_cast<int>(parsed);
        const bool on = value != 0;
        if (key == "monsters_remember")
            options.monstersRemember = on;
        else if (key == "monster_infighting")
            options.monsterInfighting = on;
        else if (key == "monster_backing")
            options.monsterBacking = on;
        else if (key == "monster_avoid_hazards")
            options.avoidHazards = on;
        else if (key == "monster_friction")
            options.monsterFriction = on;
        else if (key == "help_friends")
            options.helpFriends = on;
        else if (key == "friend_distance")
            options.friendDistance = value;
        else if (key == "comp_pursuit")
            options.compPursuit = on;
        else if (key == "comp_staylift")
            options.compStaylift = on;
        else if (key == "comp_doorstuck")
            options.compDoorstuck = on;
        else if (key == "comp_falloff")
            options.compFalloff = on;
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(rules_internal::g_rules);

} // namespace engine
