// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a launch is given: the game's arguments (sys/i_net's, d_main's), made
// from what the launcher's screens set: HOST A GAME and ONLINE (NetSetup),
// GAME DETAILS' PLAY (StartSetup), and the bots in a game.
//
#pragma once

#include "core/doomdef.h"
#include "game/d_catalog.h"
#include "launcher/model/bots.h"
#include "launcher/model/servers.h"

#include <string>
#include <vector>

namespace engine::launcher {

// HOST A GAME, ONLINE (joining), SET UP THE GAME: the network game.
struct NetSetup
{
    bool host = true;
    bool wifi = false;    // or local wireless
    bool offline = false; // hosting: no network, the bots the others
    bool listed = false;  // hosting over Wi-Fi: on the master server (off: not asked)
    int address = 0;      // joining over Wi-Fi: 0 finds one, n the n-th address typed
    int players = 4;      // the most
    int mode = 0;         // co-op, deathmatch, altdeath
    int skill = 2;        // HURT ME PLENTY
    int episode = 1;
    int map = 1;
    // OFFLINE: the bot in each other player's place (0 none, n the n-th
    // made: CUSTOMIZATION), and how well they play: -1 each its own,
    // else all at one (0 EASY .. 4 NIGHTMARE).
    int bots[MAXPLAYERS] = {};
    int botSkill = -1;
    int save = -1; // hosting: -1 a new game, else the save slot continued
};

// GAME DETAILS: how PLAY starts the game (for the game it was chosen for;
// not kept: each launch starts at the title screen, no cheats).
struct StartSetup
{
    std::string key; // the game's (CatalogEntry::key)
    int level = 0;   // 0: the title screen; else MAPnn, or (episode-1)*9+map
    int skill = 2;   // HURT ME PLENTY
    bool god = false;
    bool arsenal = false;
    bool ammo = false; // INFINITE AMMO
    bool noclip = false;
};

// Bot n of those made (1-based; none: a stand-in).
const BotProfile& botOf(const BotList& bots, int bot);
// Its skill: everyone's (skill >= 0), else its own.
int botSkill(const BotList& bots, int skill, int bot);
// -bot <slot+1> <name> <skill> [icon]: bot n in place `slot`.
std::vector<std::string> makeBotArguments(const BotList& bots, int skill, int slot, int bot);

// GAME DETAILS' PLAY: the level, skill and cheats chosen.
std::vector<std::string> makeStartArguments(const StartSetup& start, const CatalogEntry& e);

// The network game's: hosting, joining (chosen: LIST's server, else null:
// the one found), setting up an empty server (setUpServer: its address),
// or OFFLINE with bots.
std::vector<std::string> makeNetArguments(const NetSetup& net, const CatalogEntry& e,
                                          const std::string& setUpServer, const Server* chosen,
                                          const BotList& bots);

} // namespace engine::launcher
