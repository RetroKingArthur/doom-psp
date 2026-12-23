// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/g_autosave.h"

#include "core/doomstat.h"
#include "core/per_game.h"
#include "game/d_cache.h"
#include "game/d_files.h"
#include "game/g_hardcore.h"
#include "game/g_session.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <cstdio>

namespace engine {

namespace {

std::string g_game = "GAME"; // the game played (its options file's)
bool g_on = false;           // AUTO SAVE chosen for it

// The game's own options (each game its own, AUTO SAVE's alone so far):
// OPTIONS/<game>.TXT, a line an option, "<name> <value>".
std::string optionsFile()
{
    return GameFiles::gameOptionsFolder() + DC_GameFolder(g_game) + ".TXT";
}

bool readOn()
{
    auto file = platform::fileSystem().open(optionsFile(), platform::File::Mode::Read);
    if (!file || file->size() <= 0 || file->size() > 4096)
        return false;
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    if (!file->readExact(text.data(), text.size()))
        return false;
    return text.find("autosave 1") != std::string::npos;
}

void save(const char* why)
{
    if (!g_on || G_Hardcore() || !G_CanSaveItself())
        return;
    char description[SAVESTRINGSIZE];
    std::snprintf(description, sizeof description, "AUTO %s", G_SavePlace().c_str());
    G_SaveNow(kAutoSaveSlot, description);
    players[G_Session().consoleplayer].message = "AUTOSAVED";
    I_Printf("autosave: %s (%s)\n", description, why);
}

} // namespace

PER_GAME(g_on);
PER_GAME_REMADE([] { std::string("GAME").swap(g_game); });

void G_AutoSaveSetGame(const std::string& game)
{
    g_game = game;
    g_on = readOn();
    if (g_on)
        I_Printf("autosave: on for %s\n", g_game.c_str());
}

bool G_AutoSaveOn()
{
    return g_on;
}

void G_ChooseAutoSave(bool on)
{
    g_on = on;
    auto& files = platform::fileSystem();
    files.makeDirectory(GameFiles::gameOptionsFolder()); // (made when first needed)
    const std::string text = std::string("autosave ") + (on ? "1" : "0") + "\n";
    auto file = files.open(optionsFile(), platform::File::Mode::Write);
    const bool ok = file && file->write(text.data(), text.size()) == text.size();
    I_Printf("autosave: %s for %s%s\n", on ? "on" : "off", g_game.c_str(),
             ok ? "" : " (could not be kept)");
}

void G_AutoSaveLevelStarted()
{
    save("a level finished");
}

void G_AutoSaveLeaving()
{
    save("the game left");
}

} // namespace engine
