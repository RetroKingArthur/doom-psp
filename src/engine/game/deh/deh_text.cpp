// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/deh/deh_text.h"

#include "core/d_englsh.h"
#include "core/deh_tables.h"
#include "core/doomdef.h"
#include "core/dstrings.h"
#include "core/info.h"
#include "core/per_game.h"
#include "core/sounds.h"
#include "game/d_deh.h"

#include <cstring>
#include <memory>
#include <strings.h>
#include <unordered_map>

namespace engine {

namespace deh {

namespace {

// Replaced texts, by the original.
std::unordered_map<std::string, std::string> g_text;

// Names that replace sprite, sound and music names must outlive the patch
// text: kept here.
std::vector<std::unique_ptr<char[]>> g_names;

struct NamedString
{
    const char* name;
    const char* text;
};

const NamedString kStrings[] = {
#define X(name) {#name, name},
#include "game/d_deh_strings.inc"
#undef X
    {"BGFLATE1", "FLOOR4_8"},
    {"BGFLATE2", "SFLR6_1"},
    {"BGFLATE3", "MFLR8_4"},
    {"BGFLATE4", "MFLR8_3"},
    {"BGFLAT06", "SLIME16"},
    {"BGFLAT11", "RROCK14"},
    {"BGFLAT20", "RROCK07"},
    {"BGFLAT30", "RROCK17"},
    {"BGFLAT15", "RROCK13"},
    {"BGFLAT31", "RROCK19"},
    {"BGCASTCALL", "BOSSBACK"},
    // The quit messages after the first: Doom's, then Doom II's.
    {"QUITMSG1", doom1_endmsg[1]},
    {"QUITMSG2", doom1_endmsg[2]},
    {"QUITMSG3", doom1_endmsg[3]},
    {"QUITMSG4", doom1_endmsg[4]},
    {"QUITMSG5", doom1_endmsg[5]},
    {"QUITMSG6", doom1_endmsg[6]},
    {"QUITMSG7", doom1_endmsg[7]},
    {"QUITMSG8", doom2_endmsg[1]},
    {"QUITMSG9", doom2_endmsg[2]},
    {"QUITMSG10", doom2_endmsg[3]},
    {"QUITMSG11", doom2_endmsg[4]},
    {"QUITMSG12", doom2_endmsg[5]},
    {"QUITMSG13", doom2_endmsg[6]},
    {"QUITMSG14", doom2_endmsg[7]},
};

} // namespace

const OriginalNames& originalNames()
{
    static const OriginalNames names = [] {
        OriginalNames n;
        for (int i = 0; i < NUMSPRITES; ++i)
            n.sprites.emplace_back(DEH_EditSpriteNames()[i]);
        for (int i = 1; i < NUMSFX; ++i)
            n.sounds.emplace_back(S_sfx[i].name ? S_sfx[i].name : "");
        for (int i = 1; i < NUMMUSIC; ++i)
            n.music.emplace_back(S_music[i].name ? S_music[i].name : "");
        return n;
    }();
    return names;
}

const char* keepName(const std::string& s)
{
    auto copy = std::make_unique<char[]>(s.size() + 1);
    std::memcpy(copy.get(), s.c_str(), s.size() + 1);
    g_names.push_back(std::move(copy));
    return g_names.back().get();
}

void replaceText(const std::string& from, const std::string& to)
{
    const OriginalNames& names = originalNames();
    for (std::size_t i = 0; i < names.sprites.size(); ++i)
        if (names.sprites[i] == from && to.size() == 4)
            DEH_EditSpriteNames()[i] = keepName(to);
    for (std::size_t i = 0; i < names.sounds.size(); ++i)
        if (names.sounds[i] == from)
            S_sfx[i + 1].name = keepName(to);
    for (std::size_t i = 0; i < names.music.size(); ++i)
        if (names.music[i] == from)
            S_music[i + 1].name = keepName(to);
    g_text[from] = to;
}

const char* originalText(const std::string& name)
{
    for (const NamedString& s : kStrings)
        if (strcasecmp(s.name, name.c_str()) == 0)
            return s.text;
    return nullptr;
}

bool otherPortsString(const std::string& name)
{
    for (const char* prefix : {"OB_", "TAG_", "SKILL_", "TXT_", "STARTUP"})
        if (strncasecmp(name.c_str(), prefix, std::strlen(prefix)) == 0)
            return true;
    return false;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_text, g_names);

} // namespace deh

const char* DEH_StringNamed(const char* name)
{
    const char* text = deh::originalText(name);
    return text ? DEH_String(text) : nullptr;
}

const char* DEH_String(const char* original)
{
    if (!original || deh::g_text.empty())
        return original;
    const auto it = deh::g_text.find(original);
    return it == deh::g_text.end() ? original : it->second.c_str();
}

} // namespace engine
