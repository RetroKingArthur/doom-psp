// SPDX-License-Identifier: GPL-2.0-or-later
//
// Bots: computer players. Each tic a bot is given a ticcmd the way a
// player is (G_BuildTiccmd's), made from what it sees of the game; the
// game itself never knows (a demo or another console sees a player). The
// brain only reads the simulation: nothing in it changes the game's state
// or random numbers, so a game with bots plays back the same without them
// (tools/bottest.sh checks it).
//
// Asked for with -bot <place 2-4> <name> [skill 0-4 [icon]] (as many as
// there are bots; the icon a PNG under the data directory, as YOUR ICON);
// -botskill <0-4> the skill of those given none (else HARD). Each bot
// plays at its own skill. Offline, a bot plays in the place given, its commands
// put among this console's own (d_net); hosting a network game, each joins
// the server as a player of its own (sys/i_net: the places after the
// host's, in the order asked), its commands sent as a player's.
//
#pragma once

#include "core/d_ticcmd.h"

#include <string>
#include <vector>

namespace engine {

// The bots asked for (-bot, -botskill): none without them; offline, in
// the places given.
void BOT_Init();
// Their names, skills and icons, in the order of the places asked for.
struct BotWanted
{
    std::string name;
    int skill = 2;
    std::string icon; // (empty: none, its colour's head)
};
const std::vector<BotWanted>& BOT_Wanted();
// A network game: the bots in the places the server gave them (none, then
// each added: BOT_Wanted()'s).
void BOT_ClearPlaces();
void BOT_Place(int slot, const BotWanted& bot);
bool BOT_Any();
bool BOT_IsBot(int slot);
const char* BOT_Name(int slot);
// Its icon's file (null: not a bot, or none).
const char* BOT_Icon(int slot);
// Slot `slot`'s command for tic `tic` (its consistancy filled, as
// G_BuildTiccmd fills a player's).
void BOT_BuildTiccmd(int slot, int tic, ticcmd_t* cmd);

} // namespace engine
