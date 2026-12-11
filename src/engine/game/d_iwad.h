// SPDX-License-Identifier: GPL-2.0-or-later
//
// Which game to play: the launcher's choice (launcher/launcher.h), or -iwad
// (tests, the host build). Sets the game mode, mission and language and
// keeps each game's saves apart. Another game is another start-up: the
// engine reads its WADs once, at its beginning (game/d_session).
//
#pragma once

#include <string>

namespace engine {

struct CatalogEntry;

// The launcher's choice, for D_IdentifyGame (copied).
void D_SetLaunch(const CatalogEntry& entry);

// The title of the launcher's choice, "" when the game came from -iwad.
const char* D_LaunchedTitle();
// The game played, for the others: the launcher's entry (and version), or
// the IWAD's name.
std::string D_GameTitle();

// Picks the game for this run (-iwad, else the launcher's choice), sets the
// game mode, mission and language and keeps its saves apart. Returns the
// IWAD's path. Fails if there is none.
std::string D_IdentifyGame();

// Once the IWAD is loaded: tells the Ultimate Doom installed as doom.wad
// from the registered game (episode 4), and the game of an IWAD that is not
// a known one from its maps.
void D_RefineGameMode();

} // namespace engine
