// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
// DESCRIPTION:
//	System specific network interface stuff.
//
//-----------------------------------------------------------------------------


#pragma once
#include "game/d_net.h"
#include "net/net_structs.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace engine {
struct patch_t;

// A network game, as the command line asks (else false: a single
// player's):
//
//   -host <players>       host it, for up to that many (2 to 4)
//   -connect <address>[:port]   join the game hosted there
//   -join                 join the first game found nearby
//   -local                over local wireless (ad hoc) rather than UDP
//   -wifi <n>             (PSP) Wi-Fi with saved connection n, no dialog
//   -port <n>             the port (Chocolate Doom's 2342)
//   -nettimeout <seconds> silence before the host drops a player (30)
//
// Brings the network up, then the waiting room until the game starts
// (the host starts it once two or more are there, or when full; the back
// button cancels: back to the launcher). Games are Chocolate Doom's
// protocol: its players can join ours, and ours theirs. `wanted`: this
// player's settings (the host's are the game's); `settings`: the game's,
// from the server, this player's number among them.
bool I_StartNetGame(const NetGameSettings& wanted, NetGameSettings& settings);
// A game continuing a saved game (the host's `wanted.loadgame`: -host with
// -loadgame <slot>): the host's save, which it sends each of our players
// before the start (only ours join: Chocolate Doom cannot load our saves);
// once the game has started (settings.loadgame >= 0), what every console
// loads. Empty: none.
const std::vector<std::uint8_t>& I_NetSavedGame();
// While playing: takes in and sends what is due. Call often. The game
// ends here (back to the launcher) if the host is lost.
void I_NetRun();
// The saved Wi-Fi connection being connected to without the system's
// dialog (OPTIONS: MULTIPLAYER: WI-FI AUTO), while it is; else "".
const std::string& I_WifiTrying();
// Wi-Fi up, as a network game brings it up (the remembered connection, else
// the system's dialog), for the launcher's ADD MODS; `progress` is called
// while it waits, false gives up.
bool I_WifiConnect(const std::function<bool()>& progress);
// The launcher's ONLINE or HOST A GAME over Wi-Fi: begins connecting
// to the remembered connection at once (WI-FI AUTO), while the player
// chooses; what is left of it is waited for when needed. Its progress for
// the screen ("" none begun); and, not needed after all, taken down.
void I_WifiPrepare();
std::string I_WifiStatus();
void I_WifiCancel();
// The players in the network game's waiting room so far (0 before).
int I_NetWaitingPlayers();
// Still in a network game (connected to its server).
bool I_NetConnected();
void I_NetSendTiccmd(const ticcmd_t& cmd, int maketic);
// Hosting with bots (bot/b_bot.h's, asked for with -bot): each joined the
// server as a player of its own, after the host (so the places after the
// host's, in the order asked), through memory; to everyone else a player.
// Once the game has started: how many (BOT_Wanted()'s, in its order), each
// one's place and name.
int I_NetBotCount();
int I_NetBotPlayer(int bot);
const char* I_NetBotName(int bot);
// Bot player `player`'s command for tic `maketic`, sent as its own.
void I_NetSendBotTiccmd(int player, const ticcmd_t& cmd, int maketic);
// The next tic's commands of the others (not this player's), in order;
// false if not here yet.
bool I_NetTakeTic(ticcmd_t cmds[MAXPLAYERS], bool ingame[MAXPLAYERS]);
// How far the clock is set ahead to keep pace (fixed point, ms).
int I_NetOffsetMs();
// Leaving: the others told; the host's server ends the game for them.
void I_QuitNetGame();
// The socket closed and the network taken down: the game is being left.
void I_ShutdownNetwork();
// Player `player`'s icon (theirs, SETTINGS: YOUR ICON) as a picture for
// the intermission, once it has come; null if they have none (or it has
// not come yet), or this is no network game.
patch_t* I_NetPlayerIcon(int player);
// What is wrong with the network game, for the screen: the host silent
// (a joining player's), or a player (the host's), for kTroubleMs or more,
// with for how long; "" when all is well, or no network game.
std::string I_NetTrouble();

// NET STATS (when on, in a network game): the round trip to the host (a
// joining player) or to each player (the host), and packets a second in
// and out; one line each; none otherwise.
std::vector<std::string> I_NetStats();

// The same for the log, whatever NET STATS says: packets a second out and
// in since it was last asked, the round trips; "" with no network game.
std::string I_NetStatsLog();

// Player `player`'s name (theirs, SETTINGS: YOUR NAME) once known, else
// null (or no network game).
const char* I_NetPlayerName(int player);
// A player's name when no network says it (offline: you and the bots).
void I_NetSetPlayerName(int player, const std::string& name);

// A hosted game, as its host announces it.
struct NetGameInfo
{
    std::uint32_t fingerprint = 0; // what it loaded (D_GameFingerprint)
    int mode = 0;                  // 0 co-op, 1 deathmatch, 2 altdeath
    int skill = 0;                 // 0 (I'm too young to die) to 4
    int episode = 1;               // 0: no episodes (MAPxx)
    int map = 1;
    std::string title; // D_GameTitle
    std::string host;  // the host player's name (D_PlayerName)
    // A game continuing a saved game: true, and the save's name (only PSP
    // DOOM can join it).
    bool saved = false;
    std::string savedName;
};

// Where a game found was found (ONLINE's TYPE): nearby without a network,
// on this network (its broadcast), a saved server, the master server's list.
enum class NetSource
{
    AdHoc,
    Network,
    Saved,
    Internet,
};

// A game waiting for players, found by the launcher.
struct NetFound
{
    NetSource source = NetSource::Network;
    std::string address; // over Wi-Fi, "a.b.c.d:port"; local wireless, ""
    int joined = 0;
    int players = 0;
    bool playing = false; // started: takes nobody more
    NetGameInfo info;     // (a Chocolate Doom server's: its description only)
    // A Chocolate Doom (or Crispy Doom) server, not ours: no fingerprint,
    // only which game it plays (GameMode_t, GameMission_t) and its version.
    bool chocolate = false;
    bool protocolKnown = true; // (false: a Chocolate Doom before 3.0, no joining it)
    int ping = 0;              // ms (the round trip of its query)
    int gamemode = 0;
    int gamemission = 0;
    std::string version;
};

// The launcher's ONLINE: brings the network up (local wireless, or
// Wi-Fi: the system's dialog, or -wifi's connection; `progress` is called
// while waiting, false gives up) and asks for the games waiting. Local:
// those nearby. Wi-Fi, all at once: this network's (its broadcast), the
// saved servers' (`saved`, "host[:port]" each: one that does not answer is
// not listed) and the public servers Chocolate Doom's master server lists
// (if one is set). False, with why, if it cannot.
bool I_BrowseStart(bool local, const std::vector<std::string>& saved,
                   const std::function<bool()>& progress, std::string& why);
// Takes in the answers, asks again. Call every frame.
void I_BrowsePoll();
// Starts the search over (the games found forgotten).
void I_BrowseAgain();
std::vector<NetFound> I_BrowseGames();
// Stops asking. stayConnected: Wi-Fi stays up for the game about to join
// (local wireless is always taken down: the game brings it up again).
void I_BrowseStop(bool stayConnected);

} // namespace engine
