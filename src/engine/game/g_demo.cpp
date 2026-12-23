// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/g_demo.h"
#include "core/per_game.h"
#include "game/d_session.h"
#include "game/d_cache.h"
#include "game/d_demos.h"

#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/m_argv.h"
#include "core/z_zone.h"
#include "game/d_main.h"
#include "game/g_game.h"
#include "game/m_misc.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "wad/w_wad.h"
#include "game/d_options.h"
#include "game/g_session.h"
#include "play/p_level.h"
#include "play/p_tick.h"

#include <cstdio>
#include <cstring>

namespace engine {

namespace {

constexpr auto DEMOMARKER = 0x80;
// The version a recorded demo says it is (1.9: see G_BeginRecording).
constexpr int kDemoVersion = 109;

char demoname[256];
bool demorecording = false;
bool demoplayback = false;
bool netdemo = false;    // a recorded network game: no consistency checks
bool singledemo = false; // quit after playing a demo from the command line
bool timingdemo = false; // -timedemo: report the speed and quit
byte* demobuffer = nullptr;
byte* demo_p = nullptr;
byte* demoend = nullptr;
int starttime = 0; // when the level started, for -timedemo
const char* defdemoname = nullptr;
// The 2024 re-release's (KEX) demo format: 16-bit turning ("longtics")
// and weapons by their own number in 4 bits.
bool kexdemo = false;
// Where a demo ended (recorded, or played back): the two compared, the same
// if it plays back as it was played.
void logWhere(const char* how)
{
    const player_t& player = players[G_Session().consoleplayer];
    if (G_Session().gamestate != GS_LEVEL || !player.mo)
        return;
    I_Printf("demo: %s level time %d, the player at %d,%d angle %u, health %d\n", how,
             P_LevelState().leveltime, player.mo->x, player.mo->y, player.mo->angle, player.health);
}

// RECORD DEMO's (G_RecordThisLevel): recording in a game, its header to be
// written as its new game begins.
bool inGame = false;
bool beginPending = false;
// Its buffer: a tic is 4 bytes, 35 a second: half an hour.
constexpr int kInGameDemoBytes = 256 * 1024;
// A KEX demo stops two seconds after its player dies: the re-release's
// recordings end with the player's death, and those it plays differently
// (Legacy of Rust's DEMO1, 2 and 4: some detail of its new monsters still
// differs from id's) go astray when they come in, killing the player early.
constexpr int kKexDeathTics = 2 * TICRATE;
int kexDeadTics = 0;

// A KEX demo's header, after its 0xFF: "OSRS2", a 32-bit format number
// (3) and the build's id, each NUL-ended. Returns where the original
// header's fields start, or null when it is not one.
byte* kexHeader(byte* p, const byte* end)
{
    static const char kSignature[] = "OSRS2";
    if (end - p < 11 || std::memcmp(p, kSignature, sizeof(kSignature)) != 0)
        return nullptr;
    p += sizeof(kSignature);
    const int format = p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24);
    if (format != 3)
        return nullptr;
    p += 4;
    while (p < end && *p)
        ++p; // the build id
    return p < end ? p + 1 : nullptr;
}


void G_ReadDemoTiccmd(ticcmd_t* cmd)
{
    if (*demo_p == DEMOMARKER) {
        // end of demo data stream
        G_CheckDemoStatus();
        return;
    }
    if (kexdemo) {
        const player_t& player = players[G_Session().consoleplayer];
        // (Counting on from the death: a recorded "use" would bring the
        // player back.)
        if (kexDeadTics > 0 || player.playerstate != PST_LIVE)
            ++kexDeadTics;
        if (kexDeadTics > kKexDeathTics || player.playerstate == PST_REBORN) {
            G_CheckDemoStatus();
            return;
        }
    }
    cmd->forwardmove = ((signed char)*demo_p++);
    cmd->sidemove = ((signed char)*demo_p++);
    if (kexdemo) {
        cmd->angleturn = static_cast<short>(demo_p[0] | (demo_p[1] << 8));
        demo_p += 2;
    } else {
        cmd->angleturn = ((unsigned char)*demo_p++) << 8;
    }
    cmd->buttons = (unsigned char)*demo_p++;
}


void G_WriteDemoTiccmd(ticcmd_t* cmd)
{
    if (G_GameKeyDown('q')) // press q to end demo recording
        G_CheckDemoStatus();
    *demo_p++ = cmd->forwardmove;
    *demo_p++ = cmd->sidemove;
    *demo_p++ = (cmd->angleturn + 128) >> 8;
    *demo_p++ = cmd->buttons;
    demo_p -= 4;
    if (demo_p > demoend - 16) {
        // no more space
        G_CheckDemoStatus();
        return;
    }

    G_ReadDemoTiccmd(cmd); // make SURE it is exactly the same
}

} // namespace

void G_DemoTiccmd(ticcmd_t* cmd)
{
    if (demoplayback)
        G_ReadDemoTiccmd(cmd);
    // (Not a tic the world stands still in for a menu: played back, it would
    // run. Vanilla kept them: a menu opened while recording broke its demo.)
    if (demorecording && !P_MenuPausesWorld())
        G_WriteDemoTiccmd(cmd);
}

bool G_DemoPlayback()
{
    return demoplayback;
}

bool G_DemoExactWeapons()
{
    return demoplayback && kexdemo;
}

void G_FinishRecording()
{
    if (!demorecording)
        return;
    *demo_p++ = DEMOMARKER;
    M_WriteFile(demoname, demobuffer, demo_p - demobuffer);
    Z_Free(demobuffer);
    demorecording = false;
    I_Printf("Demo %s recorded\n", demoname);
    logWhere("recorded to");
}

bool G_DemoRecording()
{
    return demorecording;
}

bool G_RecordThisLevel()
{
    if (demorecording || demoplayback)
        return false;
    player_t& player = players[G_Session().consoleplayer];
    const std::string path = DD_NextPath(DC_Game());
    if (path.empty()) {
        player.message = "NO DEMO NAME FREE: DELETE SOME";
        return false;
    }
    // (In the zone, its room kept for the level: a big map's on 32 MB may
    // leave none.)
    demobuffer = static_cast<byte*>(Z_TryMalloc(kInGameDemoBytes, 1024 * 1024));
    if (!demobuffer) {
        player.message = "NOT ENOUGH MEMORY TO RECORD";
        I_Printf("demo: no room for its %d KiB in the zone\n", kInGameDemoBytes / 1024);
        return false;
    }
    std::snprintf(demoname, sizeof(demoname), "%s.LMP", path.c_str());
    demoend = demobuffer + kInGameDemoBytes;
    demo_p = demobuffer;
    demorecording = true;
    inGame = true;
    beginPending = true;
    I_Printf("demo: recording %s from the start of the level\n", demoname);
    // (Not counted in PROGRESS: a level chosen again.)
    G_NextGameNotCounted();
    G_DeferedInitNew(G_Session().gameskill, G_Session().gameepisode, G_Session().gamemap);
    return true;
}

void G_StopRecording()
{
    if (!demorecording)
        return;
    G_FinishRecording();
    inGame = false;
    beginPending = false;
    static char told[64];
    const char* slash = std::strrchr(demoname, '/');
    std::snprintf(told, sizeof told, "DEMO KEPT: %.8s", slash ? slash + 1 : demoname);
    players[G_Session().consoleplayer].message = told;
}

void G_DemoNewGame()
{
    if (beginPending) {
        beginPending = false;
        G_BeginRecording();
        return;
    }
    if (inGame && demorecording)
        G_StopRecording(); // (another game: not this demo's)
}

void G_DemoGameLoading()
{
    if (inGame && demorecording)
        G_StopRecording(); // (a save loaded: not in a demo)
}

bool G_NetDemo()
{
    return netdemo;
}

bool G_SingleDemo()
{
    return singledemo;
}

void G_SetSingleDemo()
{
    singledemo = true;
}

void G_StopDemoPlayback()
{
    demoplayback = false;
    netdemo = false;
}

void G_DemoLevelStarted()
{
    starttime = I_GetTime();
}


//
// G_RecordDemo
//
void G_RecordDemo(const char* name)
{
    int maxsize;

    G_EditSession().usergame = false;
    // Relative names are recorded into the writable save directory.
    if (M_IsAbsolutePath(name))
        snprintf(demoname, sizeof(demoname), "%s.lmp", name);
    else
        snprintf(demoname, sizeof(demoname), "%s%s.lmp",
                 platform::fileSystem().saveDirectory().c_str(), name);
    maxsize = 0x20000;
    if (const int kib = M_ParmInt("-maxdemo", 0); kib > 0)
        maxsize = kib * 1024;
    demobuffer = Z_NewArray<byte>(maxsize, PU_STATIC);
    demoend = demobuffer + maxsize;

    demorecording = true;
}


void G_BeginRecording()
{
    int i;

    demo_p = demobuffer;

    // 1.9's number, not linuxdoom's 1.10: the same game and demo format,
    // and Chocolate Doom and DOS Doom play only 109's.
    *demo_p++ = kDemoVersion;
    *demo_p++ = G_Session().gameskill;
    *demo_p++ = G_Session().gameepisode;
    *demo_p++ = G_Session().gamemap;
    *demo_p++ = G_Session().deathmatch;
    *demo_p++ = D_Options().respawnparm;
    *demo_p++ = D_Options().fastparm;
    *demo_p++ = D_Options().nomonsters;
    *demo_p++ = G_Session().consoleplayer;

    for (i = 0; i < MAXPLAYERS; i++)
        *demo_p++ = G_Session().playeringame[i];
}


//
// G_PlayDemo
//

void G_DeferedPlayDemo(const char* name)
{
    defdemoname = name;
    G_EditSession().gameaction = ga_playdemo;
}

void G_DoPlayDemo()
{
    skill_t skill;
    int i, episode, map;

    G_EditSession().gameaction = ga_nothing;
    const int lump = W_GetNumForName(defdemoname);
    demobuffer = demo_p = W_CacheLumpNumAs<byte>(lump, PU_STATIC);
    kexdemo = false;
    if (*demo_p == 0xFF) {
        // The 2024 re-release's: its own header, then the original one's
        // fields (without the version), then 5-byte tics.
        demo_p = kexHeader(demo_p + 1, demobuffer + W_LumpLength(lump));
        if (!demo_p) {
            I_Printf("Demo is in a format this game cannot play\n");
            G_EditSession().gameaction = ga_nothing;
            return;
        }
        kexdemo = true;
        kexDeadTics = 0;
    } else if (const int version = *demo_p++; version != kDemoVersion && version != VERSION) {
        // (1.9's demos, the original games' own, play the same: linuxdoom's
        // 1.10 changed no game logic.)
        I_Printf("Demo is from a different game version!\n");
        G_EditSession().gameaction = ga_nothing;
        return;
    }

    skill = static_cast<skill_t>(*demo_p++);
    episode = *demo_p++;
    map = *demo_p++;
    G_EditSession().deathmatch = *demo_p++;
    D_EditOptions().respawnparm = *demo_p++;
    D_EditOptions().fastparm = *demo_p++;
    D_EditOptions().nomonsters = *demo_p++;
    G_EditSession().consoleplayer = *demo_p++;

    for (i = 0; i < MAXPLAYERS; i++)
        G_EditSession().playeringame[i] = *demo_p++;
    if (G_Session().playeringame[1])
        G_EditSession().netgame = true;

    // don't spend a lot of time in loadlevel
    G_EditSession().precache = false;
    G_InitNew(skill, episode, map); // stops any playback
    G_EditSession().precache = true;

    G_EditSession().usergame = false;
    demoplayback = true;
    netdemo = G_Session().playeringame[1];
}

//
// G_TimeDemo
//
void G_TimeDemo(const char* name)
{
    D_EditOptions().nodrawers = M_CheckParm("-nodraw");
    timingdemo = true;
    D_EditOptions().singletics = true;

    defdemoname = name;
    G_EditSession().gameaction = ga_playdemo;
}


/* 
=================== 
= 
= G_CheckDemoStatus 
= 
= Called after a death or level completion to allow demos to be cleaned up 
= Returns true if a new demo loop action will take place 
=================== 
*/

// The run's end: the program's; with -tolauncher (tests) the game's only.
[[noreturn]] static void endRun()
{
    if (M_CheckParm("-tolauncher"))
        D_LeaveGame();
    I_Quit();
}

boolean G_CheckDemoStatus()
{
    int endtime;

    if (demoplayback) {
        I_Printf("demo: ended on episode %d map %d, level time %d tics, %s\n",
                 G_Session().gameepisode, G_Session().gamemap, P_LevelState().leveltime,
                 G_Session().gamestate == GS_LEVEL ? "in the level" : "after it");
        logWhere("played to");
    }
    if (timingdemo) {
        endtime = I_GetTime();
        const int realtics = endtime - starttime;
        I_Printf("timed %i gametics in %i realtics (%.1f fps)\n", G_Session().gametic, realtics,
                 realtics > 0 ? G_Session().gametic * (double)TICRATE / realtics : 0.0);
        endRun();
    }

    if (demoplayback) {
        if (singledemo)
            endRun();

        Z_ChangeTag(demobuffer, PU_CACHE);
        demoplayback = false;
        netdemo = false;
        G_EditSession().netgame = false;
        G_EditSession().deathmatch = false;
        G_EditSession().playeringame[1] = G_EditSession().playeringame[2] =
            G_EditSession().playeringame[3] = false;
        D_EditOptions().respawnparm = false;
        D_EditOptions().fastparm = false;
        D_EditOptions().nomonsters = false;
        G_EditSession().consoleplayer = 0;
        D_AdvanceDemo();
        return true;
    }

    if (demorecording) {
        // (RECORD DEMO's, full: kept, the game goes on.)
        if (inGame) {
            G_StopRecording();
            return false;
        }
        G_FinishRecording();
        I_Quit();
    }

    return false;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(kexdemo, kexDeadTics, demobuffer, singledemo, timingdemo, defdemoname, demoplayback,
         demorecording, demo_p, demoend, netdemo, demoname, starttime, inGame, beginPending);

} // namespace engine
