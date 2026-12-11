// SPDX-License-Identifier: GPL-2.0-or-later
//
// UMAPINFO: see g_mapinfo.h.
//
#include "game/g_mapinfo.h"
#include "core/per_game.h"

#include "core/doomstat.h"
#include "core/info.h"
#include "core/z_zone.h"
#include "sys/i_system.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <strings.h>

namespace engine {

namespace {

std::map<std::string, MapInfo> g_maps;
std::vector<EpisodeInfo> g_episodes;
bool g_episodesReplace = false;
bool g_loaded = false;

std::string upper(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// The thing names boss actions use (ZDoom's actor class names) and the
// original game's types.
struct NamedThing
{
    const char* name;
    int type;
};
const NamedThing kThings[] = {
    {"DoomPlayer", MT_PLAYER},    {"ZombieMan", MT_POSSESSED},   {"ShotgunGuy", MT_SHOTGUY},
    {"Archvile", MT_VILE},        {"Revenant", MT_UNDEAD},       {"Fatso", MT_FATSO},
    {"ChaingunGuy", MT_CHAINGUY}, {"DoomImp", MT_TROOP},         {"Demon", MT_SERGEANT},
    {"Spectre", MT_SHADOWS},      {"Cacodemon", MT_HEAD},        {"BaronOfHell", MT_BRUISER},
    {"HellKnight", MT_KNIGHT},    {"LostSoul", MT_SKULL},        {"SpiderMastermind", MT_SPIDER},
    {"Arachnotron", MT_BABY},     {"Cyberdemon", MT_CYBORG},     {"PainElemental", MT_PAIN},
    {"WolfensteinSS", MT_WOLFSS}, {"CommanderKeen", MT_KEEN},    {"BossBrain", MT_BOSSBRAIN},
    {"BossEye", MT_BOSSSPIT},     {"BossTarget", MT_BOSSTARGET}, {"ExplosiveBarrel", MT_BARREL},
};

// ---------------------------------------------------------------------------
// Tokens
// ---------------------------------------------------------------------------

struct Token
{
    enum Kind
    {
        End,
        Word,   // identifiers, numbers, true/false/clear
        String, // "..."
        Symbol, // { } = ,
    } kind = End;
    std::string text;
    int line = 0;
};

class Lexer
{
public:
    Lexer(const char* text, std::size_t length) : text_(text, length) {}

    Token next()
    {
        skipSpaceAndComments();
        Token t;
        t.line = line_;
        if (pos_ >= text_.size())
            return t;
        const char c = text_[pos_];
        if (c == '"') {
            t.kind = Token::String;
            ++pos_;
            while (pos_ < text_.size() && text_[pos_] != '"') {
                if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) {
                    const char e = text_[++pos_];
                    t.text.push_back(e == 'n' ? '\n' : e);
                } else {
                    if (text_[pos_] == '\n')
                        ++line_;
                    t.text.push_back(text_[pos_]);
                }
                ++pos_;
            }
            ++pos_; // the closing quote
            return t;
        }
        if (c == '{' || c == '}' || c == '=' || c == ',') {
            t.kind = Token::Symbol;
            t.text = c;
            ++pos_;
            return t;
        }
        t.kind = Token::Word;
        while (pos_ < text_.size()) {
            const char w = text_[pos_];
            if (std::isspace(static_cast<unsigned char>(w)) || w == '{' || w == '}' || w == '=' ||
                w == ',' || w == '"')
                break;
            if (w == '/' && pos_ + 1 < text_.size() &&
                (text_[pos_ + 1] == '/' || text_[pos_ + 1] == '*'))
                break;
            t.text.push_back(w);
            ++pos_;
        }
        return t;
    }

private:
    void skipSpaceAndComments()
    {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == '\n') {
                ++line_;
                ++pos_;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                ++pos_;
            } else if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '/') {
                while (pos_ < text_.size() && text_[pos_] != '\n')
                    ++pos_;
            } else if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '*') {
                pos_ += 2;
                while (pos_ + 1 < text_.size() && !(text_[pos_] == '*' && text_[pos_ + 1] == '/')) {
                    line_ += text_[pos_] == '\n';
                    ++pos_;
                }
                pos_ += 2;
            } else
                break;
        }
    }

    std::string text_;
    std::size_t pos_ = 0;
    int line_ = 1;
};

// ---------------------------------------------------------------------------
// The parser
// ---------------------------------------------------------------------------

class Parser
{
public:
    Parser(const char* text, std::size_t length, std::vector<std::string>& errors)
        : lexer_(text, length), errors_(errors)
    {
        advance();
    }

    void parse()
    {
        while (tok_.kind != Token::End) {
            if (tok_.kind != Token::Word || strcasecmp(tok_.text.c_str(), "map") != 0) {
                error("expected 'map'");
                return;
            }
            advance();
            const std::string name = upper(tok_.text);
            int episode = 0, map = 0;
            if (tok_.kind != Token::Word || !G_ParseMapName(name, episode, map)) {
                error("not a map name: " + tok_.text);
                return;
            }
            advance();
            if (!expect("{"))
                return;
            MapInfo& info = g_maps[name];
            info.map = name;
            while (tok_.kind != Token::End && !(tok_.kind == Token::Symbol && tok_.text == "}")) {
                if (!field(info))
                    return;
            }
            advance(); // }
        }
    }

private:
    void advance() { tok_ = lexer_.next(); }

    void error(const std::string& what)
    {
        errors_.push_back(what + " (line " + std::to_string(tok_.line) + ")");
    }

    bool expect(const char* symbol)
    {
        if (tok_.kind != Token::Symbol || tok_.text != symbol) {
            error(std::string("expected '") + symbol + "'");
            return false;
        }
        advance();
        return true;
    }

    bool isClear() const
    {
        return tok_.kind == Token::Word && strcasecmp(tok_.text.c_str(), "clear") == 0;
    }

    // A value: one string or word; several separated by commas for the
    // texts and episode/boss lists.
    std::vector<Token> values()
    {
        std::vector<Token> out;
        for (;;) {
            if (tok_.kind != Token::String && tok_.kind != Token::Word)
                break;
            out.push_back(tok_);
            advance();
            if (tok_.kind == Token::Symbol && tok_.text == ",")
                advance();
            else
                break;
        }
        return out;
    }

    bool field(MapInfo& info)
    {
        if (tok_.kind != Token::Word) {
            error("expected a key");
            return false;
        }
        const std::string key = upper(tok_.text);
        const int keyLine = tok_.line;
        advance();
        if (!expect("="))
            return false;
        const bool clear = isClear();
        const std::vector<Token> v = values();
        if (v.empty()) {
            error("no value for " + key);
            return false;
        }
        const std::string& first = v[0].text;
        auto number = [&] { return static_cast<int>(std::strtol(first.c_str(), nullptr, 10)); };
        auto boolean = [&] { return strcasecmp(first.c_str(), "true") == 0 || first == "1"; };
        auto text = [&] {
            std::string joined;
            for (std::size_t i = 0; i < v.size(); ++i) {
                if (i)
                    joined.push_back('\n');
                joined += v[i].text;
            }
            return joined;
        };

        if (key == "LEVELNAME")
            info.levelName = first;
        else if (key == "LABEL") {
            info.labelClear = clear;
            info.label = clear ? "" : first;
        } else if (key == "LEVELPIC")
            info.levelPic = upper(first);
        else if (key == "NEXT")
            info.next = upper(first);
        else if (key == "NEXTSECRET")
            info.nextSecret = upper(first);
        else if (key == "SKYTEXTURE")
            info.skyTexture = upper(first);
        else if (key == "MUSIC")
            info.music = upper(first);
        else if (key == "EXITPIC")
            info.exitPic = upper(first);
        else if (key == "ENTERPIC")
            info.enterPic = upper(first);
        else if (key == "EXITANIM")
            info.exitAnim = upper(first);
        else if (key == "ENTERANIM")
            info.enterAnim = upper(first);
        else if (key == "PARTIME")
            info.parTime = number();
        else if (key == "ENDGAME")
            info.endGame = boolean() ? 1 : 0;
        else if (key == "ENDPIC")
            info.endPic = upper(first);
        else if (key == "ENDFINALE")
            info.endFinale = upper(first);
        else if (key == "ENDBUNNY")
            info.endBunny = boolean() ? 1 : 0;
        else if (key == "ENDCAST")
            info.endCast = boolean() ? 1 : 0;
        else if (key == "NOINTERMISSION")
            info.noIntermission = boolean() ? 1 : 0;
        else if (key == "INTERTEXT") {
            info.interTextClear = clear;
            info.interText = clear ? "" : text();
        } else if (key == "INTERTEXTSECRET") {
            info.interTextSecretClear = clear;
            info.interTextSecret = clear ? "" : text();
        } else if (key == "INTERBACKDROP")
            info.interBackdrop = upper(first);
        else if (key == "INTERMUSIC")
            info.interMusic = upper(first);
        else if (key == "EPISODE") {
            if (clear) {
                g_episodes.clear();
                g_episodesReplace = true;
            } else if (v.size() >= 2) {
                EpisodeInfo e;
                e.pic = upper(v[0].text);
                e.name = v[1].text;
                e.key =
                    v.size() >= 3 && !v[2].text.empty()
                        ? static_cast<char>(std::tolower(static_cast<unsigned char>(v[2].text[0])))
                        : 0;
                e.firstMap = info.map;
                g_episodes.push_back(e);
            }
        } else if (key == "BOSSACTION") {
            if (clear) {
                info.bossActionClear = true;
                info.bossActions.clear();
            } else if (v.size() == 3) {
                const NamedThing* t =
                    std::find_if(std::begin(kThings), std::end(kThings), [&](const NamedThing& nt) {
                        return strcasecmp(nt.name, first.c_str()) == 0;
                    });
                int type = t == std::end(kThings) ? -1 : t->type;
                // Deh_Actor_<n>: a patch's thing by its number from 0
                // (DEHACKED's Thing n+1).
                if (type < 0 && strncasecmp(first.c_str(), "Deh_Actor_", 10) == 0) {
                    char* end = nullptr;
                    const long n = std::strtol(first.c_str() + 10, &end, 10);
                    if (end && *end == '\0' && end != first.c_str() + 10 && n >= 0 && n < 100000)
                        type = static_cast<int>(n);
                }
                if (type < 0)
                    errors_.push_back("boss action thing " + first + " is not supported (line " +
                                      std::to_string(keyLine) + ")");
                else
                    info.bossActions.push_back(
                        {type, static_cast<int>(std::strtol(v[1].text.c_str(), nullptr, 10)),
                         static_cast<int>(std::strtol(v[2].text.c_str(), nullptr, 10))});
            }
        }
        // Anything else (author, the re-release's kex_... keys) is ignored.
        return true;
    }

    Lexer lexer_;
    Token tok_;
    std::vector<std::string>& errors_;
};

} // namespace

void G_ParseUmapinfo(const char* text, std::size_t length, std::vector<std::string>& errors)
{
    g_loaded = true;
    Parser(text, length, errors).parse();
}

void G_LoadUmapinfo()
{
    for (int lump = 0; lump < W_NumLumps(); ++lump) {
        if (strncasecmp(lumpinfo[lump].name, "UMAPINFO", 8) != 0)
            continue;
        auto* data = W_CacheLumpNumAs<char>(lump, PU_STATIC);
        std::vector<std::string> errors;
        G_ParseUmapinfo(data, static_cast<std::size_t>(W_LumpLength(lump)), errors);
        Z_ChangeTag(data, PU_CACHE);
        I_Printf("UMAPINFO: lump %d, %u maps\n", lump, static_cast<unsigned>(g_maps.size()));
        for (std::size_t i = 0; i < errors.size() && i < 5; ++i)
            I_Printf("  %s\n", errors[i].c_str());
    }
}

const MapInfo* G_MapInfo(const std::string& map)
{
    const auto it = g_maps.find(upper(map));
    return it == g_maps.end() ? nullptr : &it->second;
}

bool G_IsSecretMap(int episode, int map)
{
    const std::string name = G_MapName(episode, map);
    for (const auto& entry : g_maps)
        if (!entry.second.nextSecret.empty() && upper(entry.second.nextSecret) == name)
            return true;
    if (D_Game().gamemode == commercial)
        return map == 31 || map == 32;
    return map == 9;
}

const MapInfo* G_MapInfo(int episode, int map)
{
    if (g_maps.empty())
        return nullptr;
    return G_MapInfo(G_MapName(episode, map));
}

const std::vector<EpisodeInfo>& G_UmapinfoEpisodes()
{
    return g_episodes;
}

bool G_UmapinfoEpisodesReplace()
{
    return g_episodesReplace;
}

bool G_HaveUmapinfo()
{
    return g_loaded;
}

std::string G_MapName(int episode, int map)
{
    char name[16];
    if (D_Game().gamemode == commercial)
        std::snprintf(name, sizeof(name), "MAP%02d", map);
    else
        std::snprintf(name, sizeof(name), "E%dM%d", episode, map);
    return name;
}

bool G_ParseMapName(const std::string& name, int& episode, int& map)
{
    const std::string n = upper(name);
    if (n.size() == 4 && n[0] == 'E' && n[2] == 'M' &&
        std::isdigit(static_cast<unsigned char>(n[1])) &&
        std::isdigit(static_cast<unsigned char>(n[3]))) {
        episode = n[1] - '0';
        map = n[3] - '0';
        return episode >= 1 && map >= 1;
    }
    if (n.size() == 5 && n.compare(0, 3, "MAP") == 0 &&
        std::isdigit(static_cast<unsigned char>(n[3])) &&
        std::isdigit(static_cast<unsigned char>(n[4]))) {
        episode = 1;
        map = (n[3] - '0') * 10 + (n[4] - '0');
        return map >= 1;
    }
    return false;
}

MapEnding G_MapEnding(const MapInfo* info)
{
    if (!info)
        return MapEnding::Default;
    if (!info->endFinale.empty() && W_CheckNumForName(info->endFinale.c_str()) >= 0)
        return MapEnding::Custom;
    if (info->endCast == 1)
        return MapEnding::Cast;
    if (info->endBunny == 1)
        return MapEnding::Bunny;
    if (!info->endPic.empty())
        return MapEnding::Picture;
    if (info->endGame == 1)
        return MapEnding::Game;
    if (info->endGame == 0 || info->endCast == 0 || info->endBunny == 0)
        return MapEnding::None;
    return MapEnding::Default;
}

void G_ClearUmapinfo()
{
    g_maps.clear();
    g_episodes.clear();
    g_episodesReplace = false;
    g_loaded = false;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_episodes, g_episodesReplace, g_maps, g_loaded);

} // namespace engine
