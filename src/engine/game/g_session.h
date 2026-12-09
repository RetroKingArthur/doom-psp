// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game in progress: what is being played (skill, episode, map,
// deathmatch, network), what the game loop is doing (state, pending
// action, pause, wipe), the tic count, the intermission's figures and
// who is playing. The names are the variables the original code used.
//
// The engine reads it through G_Session(). The game loop (g_game, d_main,
// d_net, g_demo) changes it through G_EditSession(), as do the few others
// whose job is to: the network setup (i_net), the level loader (the
// intermission's par time), the automap (switching the view) and the
// finale (ending the episode).
//
#pragma once

#include "core/d_event.h"
#include "core/doomdef.h"
#include "play/d_player.h"

namespace engine {

struct GameSession
{
    skill_t gameskill = sk_baby;
    int gameepisode = 0;
    int gamemap = 0;
    int deathmatch = 0;   // 0, 1 = deathmatch, 2 = altdeath
    bool netgame = false; // only true if packets are broadcast
    bool respawnmonsters = false;

    gamestate_t gamestate = GS_LEVEL;
    gameaction_t gameaction = ga_nothing;
    bool usergame = false; // ok to save / end game
    bool paused = false;
    bool viewactive = false;
    int wipegamestate = GS_DEMOSCREEN; // gamestate_t, or -1 to force a wipe
    bool precache = true;              // load all graphics at level start

    int gametic = 0;
    wbstartstruct_t wminfo{}; // parameters for the intermission

    int consoleplayer = 0; // player taking events and displaying
    int displayplayer = 0; // view being displayed
    bool playeringame[MAXPLAYERS] = {};
};

namespace session_internal {
// Read it through G_Session(), change it through G_EditSession().
extern GameSession g_session;
} // namespace session_internal

inline const GameSession& G_Session()
{
    return session_internal::g_session;
}

inline GameSession& G_EditSession()
{
    return session_internal::g_session;
}

} // namespace engine
