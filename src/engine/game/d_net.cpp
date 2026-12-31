// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 1993-1996 by id Software, Inc.
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's d_loop.c and
// doom/d_net.c)
//
// The game loop's tics: this player's commands made as time passes (sent
// to the server in a network game), everyone's taken in as the server
// sends them, and the tics run once all are here. Network games keep
// Chocolate Doom's timing ("new sync": the clock nudged to keep pace with
// the others); a single player's game keeps the original's.
#include "game/d_net.h"
#include "core/per_game.h"

#include "bot/b_bot.h"

#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/m_argv.h"
#include "game/d_main.h"
#include "game/d_options.h"
#include "game/d_player.h"
#include "game/g_demo.h"
#include "game/g_game.h"
#include "game/g_session.h"
#include "game/m_settings.h"
#include "net/net_structs.h"
#include "play/p_predict.h"
#include "platform/Platform.h"
#include "render/r_interp.h"
#include "sys/i_net.h"
#include "sys/i_system.h"
#include "ui/m_menu.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace engine {

namespace net_internal {
NetState g_net;
} // namespace net_internal

void D_ProcessEvents();
void G_BuildTiccmd(ticcmd_t* cmd);

namespace {

// A tic's commands, and who was in the game for it.
struct TicSet
{
    ticcmd_t cmds[MAXPLAYERS] = {};
    bool ingame[MAXPLAYERS] = {};
};

TicSet g_ticdata[BACKUPTICS];
int g_recvtic = 0; // tics received from the server
int g_localplayer = 0;
bool g_connected = false; // a network game, the server still there
bool g_newSync = false;   // Chocolate Doom's timing (network games)
bool g_lowresTurn = false;
int g_skiptics = 0;
int g_lasttime = 0;
// How long TryRunTics waits for the others before letting a frame be
// drawn (the menu works, NET STATS and the trouble show).
constexpr int kMaxStallTics = 5;

// The time in tics, the clock nudged in a network game.
int adjustedTime()
{
    if (!g_newSync)
        return I_GetTime();
    const std::int64_t ms = static_cast<std::int64_t>(platform::system().microseconds() / 1000) +
                            I_NetOffsetMs() / FRACUNIT;
    return static_cast<int>(ms * TICRATE / 1000);
}

// The same in fixed point (tics and the part of one gone).
std::int64_t adjustedTimeFixed()
{
    if (!g_newSync)
        return I_GetTimeFixed();
    const std::int64_t ms = static_cast<std::int64_t>(platform::system().microseconds() / 1000) +
                            I_NetOffsetMs() / FRACUNIT;
    return ms * TICRATE * FRACUNIT / 1000;
}

// One new command for this player, if not too far ahead of the game.
bool buildNewTic()
{
    const int gameticdiv = G_Session().gametic / D_Net().ticdup;
    I_StartTic();
    D_ProcessEvents();
    if (g_newSync) {
        if (D_Net().maketic - gameticdiv > 8)
            return false;
    } else if (D_Net().maketic - gameticdiv >= 5) {
        return false;
    }
    ticcmd_t cmd;
    std::memset(&cmd, 0, sizeof(cmd));
    G_BuildTiccmd(&cmd);
    if (g_connected) {
        I_NetSendTiccmd(cmd, D_Net().maketic);
        // Hosting with bots: theirs sent as their own (they come back from
        // the server as the others' do).
        if (BOT_Any())
            for (int i = 0; i < MAXPLAYERS; ++i)
                if (BOT_IsBot(i)) {
                    ticcmd_t botCmd;
                    BOT_BuildTiccmd(i, D_Net().maketic, &botCmd);
                    I_NetSendBotTiccmd(i, botCmd, D_Net().maketic);
                }
    }
    TicSet& set = g_ticdata[D_Net().maketic % BACKUPTICS];
    set.cmds[g_localplayer] = cmd;
    set.ingame[g_localplayer] = true;
    // Offline, the bots' (none: as without them), their commands as a
    // player's.
    if (BOT_Any() && !g_connected)
        for (int i = 0; i < MAXPLAYERS; ++i)
            if (BOT_IsBot(i)) {
                BOT_BuildTiccmd(i, D_Net().maketic, &set.cmds[i]);
                set.ingame[i] = true;
            }
    ++D_EditNet().maketic;
    return true;
}

// The others' commands, as they come.
void receiveTics()
{
    if (!g_connected)
        return;
    ticcmd_t cmds[MAXPLAYERS];
    bool ingame[MAXPLAYERS];
    while (I_NetTakeTic(cmds, ingame)) {
        TicSet& set = g_ticdata[g_recvtic % BACKUPTICS];
        for (int i = 0; i < MAXPLAYERS; ++i) {
            if (i == g_localplayer)
                continue;
            set.cmds[i] = cmds[i];
            set.ingame[i] = ingame[i];
        }
        ++g_recvtic;
    }
}

int lowTic()
{
    int low = D_Net().maketic;
    if (g_connected && g_recvtic < low)
        low = g_recvtic;
    return low;
}

// Whether frames are drawn between tics (FRAME RATE 60): not with
// duplicated tics (-dup), nor in a network game on the original's timing
// (a vanilla game's: it counts the frames), where frames come with the
// tics.
bool drawsBetweenTics()
{
    return D_Net().ticdup == 1 && (g_newSync || !g_connected) && R_InterpBetweenTics();
}

char g_exitmsg[80];

// PREDICTION's frames, and the most commands ahead since last logged.
int g_predictFrames = 0;
int g_predictMost = 0;

// A player is no longer in the commands: it left (or its connection was
// lost).
void playerQuitGame(int player)
{
    std::snprintf(g_exitmsg, sizeof(g_exitmsg), "Player %d left the game", player + 1);
    I_Printf("%s\n", g_exitmsg);
    G_EditSession().playeringame[player] = false;
    players[G_Session().consoleplayer].message = g_exitmsg;
    if (G_DemoRecording())
        G_CheckDemoStatus();
}

} // namespace

bool D_LowresTurn()
{
    return g_lowresTurn;
}

void D_PredictView(const player_t* viewer)
{
    // Prediction (always, in a network game): this player's commands made
    // and not run yet (oldest first), its own view only.
    constexpr int kMost = 16;
    if (!g_connected || D_Net().ticdup != 1 || G_DemoPlayback() ||
        viewer != &players[g_localplayer])
        return;
    ticcmd_t cmds[kMost];
    int count = 0;
    for (int tic = G_Session().gametic; tic < D_Net().maketic && count < kMost; ++tic)
        cmds[count++] = g_ticdata[tic % BACKUPTICS].cmds[g_localplayer];
    PredictedPlace before{}, after{};
    if (!P_PredictPlayer(&players[g_localplayer], cmds, count, before, after))
        return;
    R_InterpPredict(viewer, {before.x, before.y, before.viewz, before.angle},
                    {after.x, after.y, after.viewz, after.angle});
    // (Logged now and then: how far ahead it has been.)
    g_predictMost = std::max(g_predictMost, count);
    if (++g_predictFrames % 350 == 0) {
        I_Printf("prediction: %d frames predicted, up to %d commands ahead; %s\n", g_predictFrames,
                 g_predictMost, I_NetStatsLog().c_str());
        g_predictMost = 0;
    }
}

fixed_t D_FrameFraction()
{
    // -timedemo, -singletics: a frame a tic, drawn where the tic left
    // everything; the tests' -interpfrac (percent) has it part way.
    if (D_Options().singletics) {
        const fixed_t test = M_ParmInt("-interpfrac", 100) * FRACUNIT / 100;
        return test;
    }
    if (!drawsBetweenTics())
        return FRACUNIT;
    // A single player's game behind (tics made, not yet run): the latest,
    // where it is. (A network game's commands are made ahead of the tics.)
    if (!g_connected && G_Session().gametic < D_Net().maketic)
        return FRACUNIT;
    // The tics run come up to the last whole tic of time (g_lasttime, as
    // NetUpdate last saw it): how far past it the time is now.
    const std::int64_t since =
        adjustedTimeFixed() - (static_cast<std::int64_t>(g_lasttime) << FRACBITS);
    return static_cast<fixed_t>(std::clamp<std::int64_t>(since, 0, FRACUNIT));
}

void NetUpdate()
{
    if (g_connected) {
        I_NetRun();
        g_connected = I_NetConnected();
        receiveTics();
    }
    const int nowtime = adjustedTime() / D_Net().ticdup;
    int newtics = nowtime - g_lasttime;
    g_lasttime = nowtime;
    if (newtics <= 0)
        return;
    if (g_skiptics <= newtics) {
        newtics -= g_skiptics;
        g_skiptics = 0;
    } else {
        g_skiptics -= newtics;
        newtics = 0;
    }
    for (int i = 0; i < newtics; ++i)
        if (!buildNewTic())
            break;
}

void D_CheckNetGame()
{
    // What this player asks for (the controller's are the game's).
    NetGameSettings wanted;
    wanted.deathmatch = G_Session().deathmatch;
    wanted.episode = D_Options().startepisode;
    wanted.map = D_Options().startmap;
    wanted.skill = D_Options().startskill;
    wanted.nomonsters = D_Options().nomonsters;
    wanted.fastMonsters = D_Options().fastparm;
    wanted.respawnMonsters = D_Options().respawnparm;
    wanted.timelimit = D_Options().timelimit;
    // Hosting with -loadgame <slot>: the game continues that saved game
    // (I_StartNetGame sends it to the others).
    wanted.loadgame = -1;
    if (const int p = M_CheckParm("-loadgame"); p && p < myargc - 1 && M_CheckParm("-host"))
        wanted.loadgame = myargv[p + 1][0] - '0';
    wanted.newSync = M_CheckParm("-oldsync") ? 0 : 1;
    wanted.extratics = M_ParmInt("-extratics", 1);
    wanted.ticdup = M_ParmInt("-dup", 1);
    if (wanted.ticdup < 1 || wanted.ticdup > 9)
        wanted.ticdup = 1;
    switch (D_GameVersion()) {
    case GameVersion::Doom19:
        wanted.gameversion = 4; // Chocolate Doom's exe_doom_1_9
        break;
    case GameVersion::Ultimate:
        wanted.gameversion = 6; // exe_ultimate
        break;
    case GameVersion::Final:
        wanted.gameversion = 7; // exe_final
        break;
    }

    NetGameSettings settings;
    BOT_Init(); // (hosting: the bots join as players)
    G_EditSession().netgame = I_StartNetGame(wanted, settings);
    for (int i = 0; i < MAXPLAYERS; ++i)
        for (TicSet& set : g_ticdata)
            set.ingame[i] = false;
    g_recvtic = 0;
    if (G_Session().netgame) {
        D_EditOptions().autostart = true;
        G_EditSession().deathmatch = settings.deathmatch;
        D_EditOptions().startepisode = settings.episode;
        D_EditOptions().startmap = settings.map;
        D_EditOptions().startskill = static_cast<skill_t>(settings.skill);
        D_EditOptions().nomonsters = settings.nomonsters != 0;
        D_EditOptions().fastparm = settings.fastMonsters != 0;
        D_EditOptions().respawnparm = settings.respawnMonsters != 0;
        D_EditOptions().timelimit = settings.timelimit;
        g_lowresTurn = settings.lowresTurn != 0;
        G_EditSession().consoleplayer = G_EditSession().displayplayer = settings.consolePlayer;
        for (int i = 0; i < MAXPLAYERS; ++i)
            G_EditSession().playeringame[i] = i < settings.numPlayers;
        D_EditNet().ticdup = settings.ticdup;
        g_newSync = settings.newSync != 0;
        g_connected = true;
        // A saved game continued: every console loads the host's save.
        if (settings.loadgame >= 0)
            G_LoadNetGame(I_NetSavedGame(), settings.numPlayers);
        BOT_ClearPlaces();
        for (int b = 0; b < I_NetBotCount(); ++b)
            if (I_NetBotPlayer(b) >= 0) {
                // (The network's bots are BOT_Wanted()'s, in its order.)
                const BotWanted& wanted = BOT_Wanted()[static_cast<std::size_t>(b)];
                BOT_Place(I_NetBotPlayer(b), wanted);
                I_Printf("D_CheckNetGame: bot %s is player %d (skill %d)\n", I_NetBotName(b),
                         I_NetBotPlayer(b) + 1, wanted.skill);
            }
        if (settings.gameversion != wanted.gameversion)
            I_Printf("D_CheckNetGame: the server plays another executable's version (%d, "
                     "this game %d): the game may go out of sync\n",
                     settings.gameversion, wanted.gameversion);
        if (g_lowresTurn)
            I_Printf("NOTE: Turning resolution is reduced; this is probably because there is a "
                     "client recording a Vanilla demo.\n");
    } else {
        G_EditSession().consoleplayer = G_EditSession().displayplayer = 0;
        G_EditSession().playeringame[0] = true;
        D_EditNet().ticdup = 1;
        g_newSync = false;
        g_connected = false;
        // Offline with bots (-bot): a network game of one console, the bots
        // its other players (as vanilla's playback takes a game of several).
        if (BOT_Any()) {
            G_EditSession().netgame = true;
            D_EditOptions().autostart = true;
            I_NetSetPlayerName(0, D_PlayerName());
            for (int i = 1; i < MAXPLAYERS; ++i)
                if (BOT_IsBot(i)) {
                    G_EditSession().playeringame[i] = true;
                    I_NetSetPlayerName(i, BOT_Name(i));
                }
        }
    }
    g_localplayer = G_Session().consoleplayer;
    I_Printf("startskill %i  deathmatch: %i  startmap: %i  startepisode: %i\n",
             D_Options().startskill, G_Session().deathmatch, D_Options().startmap,
             D_Options().startepisode);
    I_Printf("player %i of %i (%i nodes)\n", G_Session().consoleplayer + 1,
             G_Session().netgame ? settings.numPlayers : 1,
             G_Session().netgame ? settings.numPlayers : 1);
    if (D_Options().timelimit > 0 && G_Session().deathmatch)
        I_Printf("Levels will end after %d minute%s.\n", D_Options().timelimit,
                 D_Options().timelimit > 1 ? "s" : "");
    g_lasttime = adjustedTime() / D_Net().ticdup;
}

void D_QuitNetGame()
{
    if (!G_Session().netgame || G_DemoPlayback())
        return;
    I_QuitNetGame();
    g_connected = false;
}

void TryRunTics()
{
    static int oldentertics;
    static int frameon;
    static int frameskip[4];
    static int oldnettics;
    PER_GAME(oldentertics, frameon, frameskip, oldnettics);

    const int entertic = I_GetTime() / D_Net().ticdup;

    NetUpdate();
    int lowtic = lowTic();
    const int availabletics = lowtic - G_Session().gametic / D_Net().ticdup;

    // FRAME RATE 60: no tic due, a frame is drawn between the tics instead
    // of waiting for the next. (Before the original's timing below sees the
    // call: to it, as before, each call runs tics.)
    if (availabletics <= 0 && drawsBetweenTics())
        return;

    const int realtics = entertic - oldentertics;
    oldentertics = entertic;

    int counts;
    if (g_newSync) {
        counts = availabletics;
    } else {
        // The original's: as many as real time asks, within what is here.
        if (realtics < availabletics - 1)
            counts = realtics + 1;
        else if (realtics < availabletics)
            counts = realtics;
        else
            counts = availabletics;
        if (g_connected) {
            // The first player keeps time; the others follow it.
            ++frameon;
            int key = -1;
            for (int i = 0; i < MAXPLAYERS; ++i) {
                if (G_Session().playeringame[i]) {
                    key = i;
                    break;
                }
            }
            if (key >= 0 && key != g_localplayer) {
                if (D_Net().maketic <= g_recvtic)
                    --g_lasttime;
                frameskip[frameon & 3] = oldnettics > g_recvtic;
                oldnettics = D_Net().maketic;
                if (frameskip[0] && frameskip[1] && frameskip[2] && frameskip[3])
                    g_skiptics = 1;
            }
        }
    }
    if (counts < 1)
        counts = 1;

    // Wait for the others' commands.
    while (lowtic < G_Session().gametic / D_Net().ticdup + counts) {
        NetUpdate();
        lowtic = lowTic();
        if (lowtic < G_Session().gametic / D_Net().ticdup)
            I_Error("TryRunTics: lowtic < gametic");
        if (lowtic < G_Session().gametic / D_Net().ticdup + counts) {
            // Not stuck in here: a frame is drawn, the menu works.
            if (I_GetTime() / D_Net().ticdup - entertic >= kMaxStallTics) {
                M_Ticker();
                return;
            }
            I_Yield();
        }
    }

    while (counts--) {
        TicSet& set = g_ticdata[(G_Session().gametic / D_Net().ticdup) % BACKUPTICS];
        if (!g_connected) {
            for (int i = 0; i < MAXPLAYERS; ++i)
                if (i != g_localplayer && !BOT_IsBot(i))
                    set.ingame[i] = false;
        }
        for (int t = 0; t < D_Net().ticdup; ++t) {
            if (G_Session().gametic / D_Net().ticdup > lowtic)
                I_Error("gametic>lowtic");
            const int buf = (G_Session().gametic / D_Net().ticdup) % BACKUPTICS;
            for (int i = 0; i < MAXPLAYERS; ++i) {
                D_EditNet().netcmds[i][buf] = set.cmds[i];
                // A player out of the commands left.
                if (G_Session().netgame && !G_DemoPlayback() && G_Session().playeringame[i] &&
                    !set.ingame[i])
                    playerQuitGame(i);
            }
            if (advancedemo)
                D_DoAdvanceDemo();
            M_Ticker();
            {
                const platform::PhaseScope phase(platform::Phase::Interp);
                R_InterpStoreTic();
            }
            G_Ticker();
            G_EditSession().gametic++;
            // A duplicated tic does not repeat a chat character or special.
            for (ticcmd_t& cmd : set.cmds) {
                cmd.chatchar = 0;
                if (cmd.buttons & BT_SPECIAL)
                    cmd.buttons = 0;
            }
        }
        NetUpdate(); // check for new console commands
    }
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_predictFrames, g_predictMost, g_lasttime, g_skiptics, g_connected, g_lowresTurn,
         g_localplayer, g_exitmsg, g_newSync, g_recvtic, g_ticdata, net_internal::g_net);

} // namespace engine
