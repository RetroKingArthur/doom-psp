// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a launch is given: the game's arguments (sys/i_net's, d_main's), made
// from what the launcher's screens set: HOST A GAME and ONLINE (NetSetup),
// The bots in a game.
//
#pragma once

#include "core/doomdef.h"
#include "game/d_catalog.h"
#include "launcher/games/model/bots.h"
#include "launcher/network/server_list.h"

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

// Bot n of those made (1-based; none: a stand-in).
const BotProfile& botOf(const BotList& bots, int bot);
// Its skill: everyone's (skill >= 0), else its own.
int botSkill(const BotList& bots, int skill, int bot);
// -bot <slot+1> <name> <skill> [icon]: bot n in place `slot`.
std::vector<std::string> makeBotArguments(const BotList& bots, int skill, int slot, int bot);

// The network game's: hosting, joining (chosen: LIST's server, else null:
// the one found), setting up an empty server (setUpServer: its address),
// or OFFLINE with bots.
std::vector<std::string> makeNetArguments(const NetSetup& net, const CatalogEntry& e,
                                          const std::string& setUpServer, const Server* chosen,
                                          const BotList& bots);

} // namespace engine::launcher
