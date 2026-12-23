// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_cache.h"
#include "core/per_game.h"
#include "game/d_records.h"
#include "game/g_autosave.h"
#include "game/d_iwad.h"
#include "game/d_mods.h"
#include "game/d_catalog.h"

#include "core/doomstat.h"
#include "wad/w_wad.h"
#include "core/m_argv.h"
#include "game/m_misc.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <memory>
#include <strings.h>

namespace engine {

namespace game_internal {
GameIdentity g_game;
} // namespace game_internal

using game_internal::g_game;

namespace {

struct KnownIwad
{
    const char* file;
    GameMode_t mode;
    GameMission_t mission;
    const char* name;
    // Tells this game's saves apart from the others'. Freedoom: Phase 2
    // keeps the slot names saves had before games were kept apart: it is
    // the game the port picked when only the Freedoom IWADs were present.
    const char* saveId;
};

// In order of preference.
constexpr KnownIwad kKnownIwads[] = {
    {"doom2f.wad", commercial, doom2, "Doom II (French)", "DOOM2F"},
    {"doom2.wad", commercial, doom2, "Doom II", "DOOM2"},
    {"plutonia.wad", commercial, pack_plut, "The Plutonia Experiment", "PLUTONIA"},
    {"tnt.wad", commercial, pack_tnt, "TNT: Evilution", "TNT"},
    {"doomu.wad", retail, doom, "The Ultimate Doom", "DOOMU"},
    {"doom.wad", registered, doom, "Doom", "DOOM"},
    {"doom1.wad", shareware, doom, "Doom Shareware", "DOOM1"},
    {"freedoom2.wad", commercial, doom2, "Freedoom: Phase 2", ""},
    {"freedm.wad", commercial, doom2, "FreeDM", "FREEDM"},
    {"freedoom1.wad", retail, doom, "Freedoom: Phase 1", "FREEDOOM1"},
};

// A save id for an IWAD that is not a known one: its name, letters and
// digits only.
std::string saveIdFor(const std::string& path)
{
    const std::size_t slash = path.find_last_of("/\\:");
    std::string id;
    for (std::size_t i = slash == std::string::npos ? 0 : slash + 1; i < path.size(); ++i) {
        const auto c = static_cast<unsigned char>(path[i]);
        if (c == '.')
            break;
        if (std::isalnum(c) && id.size() < 12)
            id.push_back(static_cast<char>(std::toupper(c)));
    }
    return id;
}

std::unique_ptr<CatalogEntry> g_launch;
std::string g_iwadTitle; // a game started with -iwad: its name

// The game played's own files, by its save id (else its title): its saves
// (`shown` names them in the system's browser), cache, records and options.
void setGameFiles(const std::string& saveId, const std::string& title, const std::string& shown)
{
    const std::string game = saveId.empty() ? title : saveId;
    platform::saveStorage().setGame(saveId, shown);
    DC_SetGame(game);
    DR_SetGame(game);
    G_AutoSaveSetGame(game);
}

} // namespace

void D_SetLaunch(const CatalogEntry& entry)
{
    g_launch = std::make_unique<CatalogEntry>(entry);
}

const char* D_LaunchedTitle()
{
    return g_launch ? g_launch->title.c_str() : "";
}

std::string D_GameTitle()
{
    if (!g_launch)
        return g_iwadTitle;
    const std::string title = D_EntryTitle(*g_launch);
    return g_launch->version.empty() ? title : title + " (" + g_launch->version + ")";
}

std::string D_IdentifyGame()
{
    auto& fs = platform::fileSystem();
    const std::string& dir = fs.dataDirectory();

    // -iwad <file> selects explicitly; the mode is inferred from the name
    // when known, otherwise from the lumps once the WAD is loaded.
    const int p = M_CheckParm("-iwad");
    if (p && p < myargc - 1) {
        std::string path = myargv[p + 1];
        if (!M_IsAbsolutePath(path.c_str()))
            path = dir + path;
        g_game.gamemode = indetermined;
        std::string saveId = saveIdFor(path);
        std::string title = saveId;
        for (const KnownIwad& iwad : kKnownIwads) {
            const std::size_t n = std::strlen(iwad.file);
            if (path.size() >= n && strcasecmp(path.c_str() + path.size() - n, iwad.file) == 0) {
                g_game.gamemode = iwad.mode;
                g_game.gamemission = iwad.mission;
                saveId = iwad.saveId;
                title = iwad.name;
            }
        }
        setGameFiles(saveId, title, title);
        g_iwadTitle = title;
        return path;
    }

    if (!g_launch)
        I_Error("No game found in %s\n\n"
                "Copy your Doom WADs (doom.wad, doom2.wad, tnt.wad,\n"
                "plutonia.wad... from any release) or freedoom1/2.wad\n"
                "into that folder.",
                dir.c_str());
    g_game.gamemode = g_launch->mode;
    g_game.gamemission = g_launch->mission;
    if (g_launch->french) {
        // C'est ridicule!
        // Let's handle languages in config files, okay?
        g_game.language = french;
        I_Printf("French version\n");
    }
    setGameFiles(g_launch->saveId, g_launch->title, D_EntryTitle(*g_launch));
    return g_launch->iwad;
}

// Ultimate DOOM is frequently installed as doom.wad; it is told apart
// from the registered game by the presence of episode 4.
void D_RefineGameMode()
{
    if (g_game.gamemode == registered && W_CheckNumForName("E4M1") >= 0)
        g_game.gamemode = retail;
    if (g_game.gamemode == indetermined) {
        if (W_CheckNumForName("MAP01") >= 0)
            g_game.gamemode = commercial;
        else if (W_CheckNumForName("E4M1") >= 0)
            g_game.gamemode = retail;
        else if (W_CheckNumForName("E2M1") >= 0)
            g_game.gamemode = registered;
        else
            g_game.gamemode = shareware;
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_iwadTitle, g_launch, game_internal::g_game);

} // namespace engine
