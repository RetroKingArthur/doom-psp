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
// $Log:$
//
// DESCRIPTION:  none
//
//-----------------------------------------------------------------------------


#include <cmath>
#include <cstdio>
#include <algorithm>
#include <iterator>
#include <utility>
#include <cstring>
#include <cstdlib>

#include "core/m_memory.h"
#include "game/g_mapinfo.h"
#include "core/per_game.h"
#include "core/deh_tables.h"
#include "core/deh_misc.h"
#include "core/doomdef.h"
#include "core/doomstat.h"

#include "core/z_zone.h"
#include "ui/f_finale.h"
#include "core/m_argv.h"
#include "game/m_misc.h"
#include "ui/m_menu.h"
#include "core/m_random.h"
#include "sys/i_busy.h"
#include "sys/i_system.h"

#include "play/p_local.h"
#include "play/p_setup.h"
#include "play/p_saveg.h"
#include "play/p_tick.h"

#include "game/d_main.h"

#include "ui/wi_stuff.h"
#include "ui/hu_stuff.h"
#include "ui/st_stuff.h"
#include "ui/am_map.h"

// Needs access to LFB.
#include "render/v_video.h"

#include "wad/w_wad.h"

#include "play/p_play.h"
#include "render/r_local.h"

#include "sound/s_sound.h"

// Data.
#include "core/dstrings.h"
#include "core/sounds.h"

// SKY handling - still the wrong place.
#include "render/r_data.h"
#include "render/r_sky.h"


#include "game/g_game.h"
#include "game/g_autosave.h"
#include "game/g_hardcore.h"
#include "game/g_demo.h"
#include "game/d_perf.h"
#include "game/d_records.h"
#include <cstdint>
#include <string>
#include <vector>
#include "game/d_synclog.h"
#include "platform/Platform.h"
#include "sys/i_input.h"
#include "core/d_items.h"
#include "game/m_settings.h"
#include "game/d_options.h"
#include "game/g_session.h"
#include "game/d_net.h"

namespace engine {


// File-private functions used before their definition.
void G_PlayerReborn(int player);

static void G_DoReborn(int playernum);

// ID24's resetting exits: the next level starts every player over.
static bool g_resetInventory = false;

static void G_DoLoadLevel();
static void G_DoNewGame();
static void G_DoLoadGame();
static void G_DoCompleted();
void G_DoVictory();
static void G_DoWorldDone();
static void G_DoSaveGame();


namespace session_internal {
GameSession g_session;
} // namespace session_internal

static boolean sendpause; // send a pause event next tic
static boolean sendsave;  // send a save event next tic

player_t players[MAXPLAYERS];

static int levelstarttic; // gametic at level start

// (A byte, Chocolate Doom's: its players check ours.)
static byte consistancy[MAXPLAYERS][BACKUPTICS];

short G_Consistancy(int player, int tic)
{
    return consistancy[player][tic % BACKUPTICS];
}


//
// controls (have defaults)
//


constexpr auto TURBOTHRESHOLD = 0x32;

static fixed_t forwardSpeeds[2] = {0x19, 0x32};
static fixed_t sideSpeeds[2] = {0x18, 0x28};
const fixed_t (&forwardmove)[2] = forwardSpeeds;
const fixed_t (&sidemove)[2] = sideSpeeds;

// The fastest a player may move, either way: the running speed, which
// -turbo scales.
static fixed_t MAXPLMOVE()
{
    return forwardmove[1];
}

void G_SetTurbo(int scale)
{
    forwardSpeeds[0] = forwardSpeeds[0] * scale / 100;
    forwardSpeeds[1] = forwardSpeeds[1] * scale / 100;
    sideSpeeds[0] = sideSpeeds[0] * scale / 100;
    sideSpeeds[1] = sideSpeeds[1] * scale / 100;
}
static fixed_t angleturn[3] = {640, 1280, 320}; // + slow turn

constexpr auto SLOWTURNTICS = 6;

constexpr auto NUMKEYS = 256;

static boolean gamekeydown[NUMKEYS];

bool G_GameKeyDown(int key)
{
    return key >= 0 && key < NUMKEYS && gamekeydown[key];
}
static int turnheld; // for accelerative turning

boolean mousearray[4];
static boolean* mousebuttons = &mousearray[1]; // allow [-1]

// mouse values are used once
static int mousex;
static int mousey;

static int dclicktime;
static int dclickstate;
static int dclicks;
static int dclicktime2;
static int dclickstate2;
static int dclicks2;

// joystick values are repeated
static int joyxmove;
static int joyymove;
boolean joyarray[5];
static boolean* joybuttons = &joyarray[1]; // allow [-1]

static int savegameslot;
static char savedescription[32];


constexpr auto BODYQUESIZE = 32;

static mobj_t* bodyque[BODYQUESIZE];
static int bodyqueslot;

void G_ResetBodyQueue()
{
    bodyqueslot = 0;
}

static void* statcopy;


//
// G_BuildTiccmd
// Builds a ticcmd from all of the available inputs
// or reads it from the demo buffer.
// If recording a demo, write it out
//
//
// Analog stick helpers. Axis values are -32767..32767.
//
static int G_AnalogAxis(int axis, int fullspeed, int sensitivity)
{
    return (int)(((long long)axis * fullspeed * sensitivity) / (32767LL * 100));
}

// (TURN RESPONSE: the push's square, its power 1.5, or itself; the sign kept.)
static int G_AnalogTurn(int axis, int fullspeed, int sensitivity, int response)
{
    const long long a = axis;
    const long long size = a < 0 ? -a : a;
    long long curved = a;
    if (response == kTurnSmooth)
        curved = a * size / 32767;
    else if (response == kTurnBalanced)
        curved = a * static_cast<long long>(std::sqrt(static_cast<double>(size * 32767))) / 32767;
    return (int)((curved * fullspeed * sensitivity) / (32767LL * 100));
}

//
// Weapon cycling for pads (no number keys). Order matches the HUD slots,
// with the chainsaw after the fist and the super shotgun after the shotgun.
// Returns the weapon number to encode in BT_CHANGE, or -1.
//
// The weapon owned (and with the ammo to fire) after `from` (dir 1) or
// before it (-1), round; wp_nochange: none.
static weapontype_t G_WeaponAfter(const player_t* player, weapontype_t from, int dir)
{
    static const weapontype_t order[] = {wp_fist,    wp_chainsaw,     wp_pistol,
                                         wp_shotgun, wp_supershotgun, wp_chaingun,
                                         wp_missile, wp_plasma,       wp_bfg};
    const int count = sizeof(order) / sizeof(order[0]);
    const weapontype_t current = from;

    int index = 0;
    for (int i = 0; i < count; i++)
        if (order[i] == current)
            index = i;

    for (int step = 1; step < count; step++) {
        const weapontype_t w = order[(index + dir * step + count * 2) % count];
        if (!player->weaponowned[w])
            continue;
        if (w == wp_supershotgun && D_Game().gamemode != commercial)
            continue;
        const ammotype_t ammo = weaponinfo[w].ammo;
        const int needed =
            (w == wp_bfg) ? DEH_Misc().bfgCellsPerShot : (w == wp_supershotgun ? 2 : 1);
        if (ammo != am_noammo && player->ammo[ammo] < needed)
            continue;
        return w;
    }
    return wp_nochange;
}

static weapontype_t G_CurrentWeapon(const player_t* player)
{
    return player->pendingweapon != wp_nochange ? player->pendingweapon : player->readyweapon;
}

// A weapon as BT_CHANGE carries it. (The super shotgun has no slot of its
// own: P_PlayerThink upgrades a shotgun request to it when owned.)
static int G_WeaponSlot(weapontype_t w)
{
    return w == wp_supershotgun ? wp_shotgun : w;
}

static int G_CycleWeapon(player_t* player, int dir)
{
    const weapontype_t w = G_WeaponAfter(player, G_CurrentWeapon(player), dir);
    return w == wp_nochange ? -1 : G_WeaponSlot(w);
}

// WEAPON SELECT (HOLD): the weapon chosen while it is held (wp_nochange: not
// held). Only this console's: what reaches the game is the change on release.
static weapontype_t g_weaponChoice = wp_nochange;

bool G_WeaponChoice(int& chosen, int& before, int& after)
{
    if (g_weaponChoice == wp_nochange)
        return false;
    const player_t* const player = &players[G_Session().consoleplayer];
    chosen = g_weaponChoice;
    before = G_WeaponAfter(player, g_weaponChoice, -1);
    after = G_WeaponAfter(player, g_weaponChoice, 1);
    return true;
}

// While held, its two buttons (KEY_WEAPPICK*) move the choice; let go, the weapon
// chosen is asked for.
static void G_WeaponSelect(ticcmd_t* cmd)
{
    static boolean nextHeld, prevHeld;
    PER_GAME(nextHeld, prevHeld);
    player_t* const player = &players[G_Session().consoleplayer];
    const bool held = gamekeydown[KEY_WEAPSELECT] && player->mo && player->health > 0;
    if (!held) {
        if (g_weaponChoice != wp_nochange && g_weaponChoice != G_CurrentWeapon(player) &&
            !(cmd->buttons & BT_CHANGE))
            cmd->buttons |= BT_CHANGE | (G_WeaponSlot(g_weaponChoice) << BT_WEAPONSHIFT);
        g_weaponChoice = wp_nochange;
        return;
    }
    if (g_weaponChoice == wp_nochange)
        g_weaponChoice = G_CurrentWeapon(player);
    const boolean next = gamekeydown[KEY_WEAPPICKNEXT];
    const boolean prev = gamekeydown[KEY_WEAPPICKPREV];
    const int dir = next && !nextHeld ? 1 : prev && !prevHeld ? -1 : 0;
    nextHeld = next;
    prevHeld = prev;
    if (dir) {
        const weapontype_t w = G_WeaponAfter(player, g_weaponChoice, dir);
        if (w != wp_nochange)
            g_weaponChoice = w;
    }
}

void G_BuildTiccmd(ticcmd_t* cmd)
{
    int i;
    boolean strafe;
    boolean bstrafe;
    int speed;
    int tspeed;
    int forward;
    int side;

    ticcmd_t* base;

    base = I_BaseTiccmd(); // empty, or external driver
    memcpy(cmd, base, sizeof(*cmd));

    cmd->consistancy = consistancy[G_Session().consoleplayer][D_Net().maketic % BACKUPTICS];


    strafe = gamekeydown[M_Settings().key_strafe] || mousebuttons[M_Settings().mousebstrafe] ||
             joybuttons[M_Settings().joybstrafe];
    speed = gamekeydown[M_Settings().key_speed] || joybuttons[M_Settings().joybspeed];
    // With always-run, the run key walks instead.
    if (M_Settings().always_run)
        speed = !speed;

    forward = side = 0;

    // use two stage accelerative turning
    // on the keyboard and joystick
    if (gamekeydown[M_Settings().key_right] || gamekeydown[M_Settings().key_left])
        turnheld += D_Net().ticdup;
    else
        turnheld = 0;

    if (turnheld < SLOWTURNTICS)
        tspeed = 2; // slow turn
    else
        tspeed = speed;

    // The stick (STICK, joy_stick_mode): up and down walk; left and right
    // turn (MOVE + TURN) or strafe (MOVE + STRAFE), the strafe button
    // swapping the two; OFF, nothing.
    const int stickMode = M_Settings().joy_stick_mode;
    const int stickX = stickMode == kStickOff ? 0 : joyxmove;
    const int stickY = stickMode == kStickOff ? 0 : joyymove;
    const bool stickStrafes = (stickMode == kStickMoveStrafe) != (strafe != 0);
    // TURN SPEED: the buttons' turning too (100%: Doom's own).
    const int keyTurn = angleturn[tspeed] * M_Settings().joy_turn_sensitivity / 100;

    // let movement keys cancel each other out
    if (strafe) {
        if (gamekeydown[M_Settings().key_right]) {
            // I_Printf ("strafe right\n");
            side += sidemove[speed];
        }
        if (gamekeydown[M_Settings().key_left]) {
            //	I_Printf ("strafe left\n");
            side -= sidemove[speed];
        }
    } else {
        if (gamekeydown[M_Settings().key_right])
            cmd->angleturn -= keyTurn;
        if (gamekeydown[M_Settings().key_left])
            cmd->angleturn += keyTurn;
    }
    if (stickStrafes) {
        side += G_AnalogAxis(stickX, sidemove[speed], M_Settings().joy_move_sensitivity);
    } else {
        // Full speed at the rim; nearer the centre as TURN RESPONSE says.
        cmd->angleturn -= G_AnalogTurn(stickX, angleturn[speed], M_Settings().joy_turn_sensitivity,
                                       M_Settings().joy_turn_response);
    }

    if (gamekeydown[M_Settings().key_up]) {
        // I_Printf ("up\n");
        forward += forwardmove[speed];
    }
    if (gamekeydown[M_Settings().key_down]) {
        // I_Printf ("down\n");
        forward -= forwardmove[speed];
    }
    forward -= G_AnalogAxis(stickY, forwardmove[speed], M_Settings().joy_move_sensitivity);
    if (gamekeydown[M_Settings().key_straferight])
        side += sidemove[speed];
    if (gamekeydown[M_Settings().key_strafeleft])
        side -= sidemove[speed];

    // buttons
    cmd->chatchar = HU_dequeueChatChar();

    if (gamekeydown[M_Settings().key_fire] || mousebuttons[M_Settings().mousebfire] ||
        joybuttons[M_Settings().joybfire])
        cmd->buttons |= BT_ATTACK;

    if (gamekeydown[M_Settings().key_use] || joybuttons[M_Settings().joybuse]) {
        cmd->buttons |= BT_USE;
        // clear double clicks if hit use button
        dclicks = 0;
    }

    // chainsaw overrides
    for (i = 0; i < NUMWEAPONS - 1; i++)
        if (gamekeydown['1' + i]) {
            cmd->buttons |= BT_CHANGE;
            cmd->buttons |= i << BT_WEAPONSHIFT;
            break;
        }

    // Next/previous weapon (pad). Edge triggered.
    {
        static boolean nextheld, prevheld;
        PER_GAME(nextheld, prevheld);
        const boolean next = gamekeydown[KEY_WEAPNEXT];
        const boolean prev = gamekeydown[KEY_WEAPPREV];
        int dir = 0;
        if (next && !nextheld)
            dir = 1;
        else if (prev && !prevheld)
            dir = -1;
        nextheld = next;
        prevheld = prev;
        if (dir && !(cmd->buttons & BT_CHANGE)) {
            const int w = G_CycleWeapon(&players[G_Session().consoleplayer], dir);
            if (w >= 0)
                cmd->buttons |= BT_CHANGE | (w << BT_WEAPONSHIFT);
        }
    }

    G_WeaponSelect(cmd);

    // mouse
    if (mousebuttons[M_Settings().mousebforward])
        forward += forwardmove[speed];

    // forward double click
    if (mousebuttons[M_Settings().mousebforward] != dclickstate && dclicktime > 1) {
        dclickstate = mousebuttons[M_Settings().mousebforward];
        if (dclickstate)
            dclicks++;
        if (dclicks == 2) {
            cmd->buttons |= BT_USE;
            dclicks = 0;
        } else
            dclicktime = 0;
    } else {
        dclicktime += D_Net().ticdup;
        if (dclicktime > 20) {
            dclicks = 0;
            dclickstate = 0;
        }
    }

    // strafe double click
    bstrafe = mousebuttons[M_Settings().mousebstrafe] || joybuttons[M_Settings().joybstrafe];
    if (bstrafe != dclickstate2 && dclicktime2 > 1) {
        dclickstate2 = bstrafe;
        if (dclickstate2)
            dclicks2++;
        if (dclicks2 == 2) {
            cmd->buttons |= BT_USE;
            dclicks2 = 0;
        } else
            dclicktime2 = 0;
    } else {
        dclicktime2 += D_Net().ticdup;
        if (dclicktime2 > 20) {
            dclicks2 = 0;
            dclickstate2 = 0;
        }
    }

    forward += mousey;
    if (strafe)
        side += mousex * 2;
    else
        cmd->angleturn -= mousex * 0x8;

    mousex = mousey = 0;

    if (forward > MAXPLMOVE())
        forward = MAXPLMOVE();
    else if (forward < -MAXPLMOVE())
        forward = -MAXPLMOVE();
    if (side > MAXPLMOVE())
        side = MAXPLMOVE();
    else if (side < -MAXPLMOVE())
        side = -MAXPLMOVE();

    cmd->forwardmove += forward;
    cmd->sidemove += side;

    // special buttons
    if (sendpause) {
        sendpause = false;
        cmd->buttons = BT_SPECIAL | BTS_PAUSE;
    }

    if (sendsave) {
        sendsave = false;
        cmd->buttons = BT_SPECIAL | BTS_SAVEGAME | (savegameslot << BTS_SAVESHIFT);
    }

    // Coarse turning (a network game where a player records a vanilla
    // demo: only whole 256ths travel): rounded, what is left over carried
    // to the next tic (Chocolate Doom's).
    if (D_LowresTurn()) {
        static short carry = 0;
        PER_GAME(carry);
        const auto desired = static_cast<short>(cmd->angleturn + carry);
        cmd->angleturn = static_cast<short>((desired + 128) & 0xff00);
        carry = static_cast<short>(desired - cmd->angleturn);
    }
}


//
// G_DoLoadLevel
//

// The sky: the original game's by map (Doom II) or episode (Doom), or the
// map's UMAPINFO skytexture. (linuxdoom compared gamemode against
// GameMission_t values here; retail equals pack_plut numerically, so
// Ultimate DOOM got Doom II skies.)
static void G_SetSky()
{
    const char* sky = "SKY1";
    if ((D_Game().gamemode == commercial) || (D_Game().gamemission == pack_tnt) ||
        (D_Game().gamemission == pack_plut)) {
        sky = G_Session().gamemap < 12 ? "SKY1" : G_Session().gamemap < 21 ? "SKY2" : "SKY3";
    } else {
        static const char* const kEpisodeSkies[] = {"SKY1", "SKY2", "SKY3", "SKY4"};
        const int episode = G_Session().gameepisode;
        sky = kEpisodeSkies[(episode >= 1 && episode <= 4 ? episode : 4) - 1];
    }
    R_EditData().skytexture = R_TextureNumForName(sky);
    const MapInfo* info = G_MapInfo(G_Session().gameepisode, G_Session().gamemap);
    if (info && !info->skyTexture.empty() &&
        R_CheckTextureNumForName(info->skyTexture.c_str()) >= 0)
        R_EditData().skytexture = R_CheckTextureNumForName(info->skyTexture.c_str());
    R_SkyLevelStarted();
}

// Whether this game's levels count as finished (d_records: GAME DETAILS'
// PROGRESS): a game started from NEW GAME or the title screen, not
// at a level chosen (-warp, IDCLEV, GAME DETAILS' LEVEL), no cheat used
// since (typed, or GAME DETAILS': D_Options().startcheats), with monsters;
// kept in a save. A demo played, a deathmatch: never.
static bool g_fair = false;
static bool g_nextFair = true; // the next G_InitNew's (cleared for a level chosen)

void G_NextGameNotCounted()
{
    g_nextFair = false;
}

void G_MarkCheated()
{
    if (g_fair && !G_DemoPlayback())
        I_Printf("records: a cheat used: this game's levels no longer count as finished\n");
    g_fair = false;
}

// Played without help: no cheats, monsters there, not a demo or deathmatch.
static bool G_PlayedUnaided()
{
    const player_t& player = players[G_Session().consoleplayer];
    return !D_Options().startcheats && !D_Options().nomonsters && !G_DemoPlayback() &&
           !G_Session().deathmatch && !(player.cheats & (CF_GODMODE | CF_NOCLIP | CF_INFINITEAMMO));
}

bool G_CanSaveItself()
{
    const player_t& player = players[G_Session().consoleplayer];
    return !G_Session().netgame && !G_DemoPlayback() && !G_DemoRecording() &&
           G_Session().gamestate == GS_LEVEL && player.mo && player.playerstate != PST_DEAD;
}

std::string G_SavePlace()
{
    static const char* const kSkills[] = {"ITYTD", "HNTR", "HMP", "UV", "NM"};
    return G_MapName(D_Game().gamemode == commercial ? 1 : G_Session().gameepisode,
                     G_Session().gamemap) +
           " " + kSkills[std::clamp(static_cast<int>(G_Session().gameskill), 0, 4)];
}

bool G_LevelsCount()
{
    return g_fair && G_PlayedUnaided();
}

bool G_HardcoreLevelsCount()
{
    return G_Hardcore() && G_PlayedUnaided();
}

std::vector<GameLevel> G_Levels()
{
    std::vector<GameLevel> levels;
    char lump[9];
    if (D_Game().gamemode == commercial) {
        for (int map = 1; map <= 99; ++map) {
            std::snprintf(lump, sizeof lump, "MAP%02d", map);
            if (W_CheckNumForName(lump) >= 0)
                levels.push_back({1, map});
        }
        return levels;
    }
    for (int episode = 1; episode <= 9; ++episode)
        for (int map = 1; map <= 9; ++map) {
            std::snprintf(lump, sizeof lump, "E%dM%d", episode, map);
            if (W_CheckNumForName(lump) >= 0)
                levels.push_back({episode, map});
        }
    return levels;
}

bool G_CanChooseLevel()
{
    return !G_Session().netgame && !G_DemoPlayback() && !G_DemoRecording();
}

void G_StartAtLevel(skill_t skill, const GameLevel& level)
{
    if (!G_CanChooseLevel())
        return;
    G_NextGameNotCounted();
    G_DeferedInitNew(skill, level.episode, level.map);
}

bool G_CheatsAllowed()
{
    return G_CanChooseLevel() && !G_Hardcore() && G_Session().gamestate == GS_LEVEL &&
           players[G_Session().consoleplayer].mo != nullptr;
}

int G_CheatsOn()
{
    const int cheats = players[G_Session().consoleplayer].cheats;
    return (cheats & CF_GODMODE ? kStartGod : 0) | (cheats & CF_NOCLIP ? kStartNoclip : 0) |
           (cheats & CF_INFINITEAMMO ? kStartAmmo : 0);
}

// (As the typed ones and the start's.)
static void G_GiveCheat(player_t& player, int cheat, bool on)
{
    const auto flag = [&player, on](int bit) {
        player.cheats = on ? player.cheats | bit : player.cheats & ~bit;
    };
    if (cheat & kStartGod) {
        flag(CF_GODMODE);
        if (on)
            player.health = player.mo->health = DEH_Misc().godModeHealth;
    }
    if (cheat & kStartNoclip)
        flag(CF_NOCLIP);
    if (cheat & kStartAmmo)
        flag(CF_INFINITEAMMO);
    if ((cheat & kStartArsenal) && on) {
        // As IDKFA.
        player.armorpoints = DEH_Misc().idkfaArmor;
        player.armortype = DEH_Misc().idkfaArmorClass;
        std::fill(std::begin(player.weaponowned), std::end(player.weaponowned), true);
        std::copy(std::begin(player.maxammo), std::end(player.maxammo), std::begin(player.ammo));
        std::fill(std::begin(player.cards), std::end(player.cards), true);
    }
}

void G_SetCheat(int cheat, bool on)
{
    if (!G_CheatsAllowed())
        return;
    G_MarkCheated();
    G_GiveCheat(players[G_Session().consoleplayer], cheat, on);
}

// The cheats the game was started with (D_Options().startcheats), due as a
// level or a saved game begins: given on the next tic, when a demo started
// is known to be one (its level loads before it says so).
static bool g_startCheatsDue = false;

static void G_GiveStartCheats()
{
    const int cheats = D_Options().startcheats;
    if (!cheats || G_Session().netgame || G_DemoPlayback() || G_DemoRecording())
        return;
    player_t& player = players[G_Session().consoleplayer];
    if (player.mo)
        G_GiveCheat(player, cheats, true);
}

static void G_DoLoadLevel()
{
    int i;

    // Set the sky map.
    // First thing, we have a dummy sky texture name,
    //  a flat. The data is in the WAD only because
    //  we look for an actual index, instead of simply
    //  setting one.
    R_EditData().skyflatnum = R_FlatNumForName(SKYFLATNAME);

    G_SetSky();

    levelstarttic = G_Session().gametic; // for time calculation

    if (G_Session().wipegamestate == GS_LEVEL)
        G_EditSession().wipegamestate = -1; // force a wipe

    G_EditSession().gamestate = GS_LEVEL;

    for (i = 0; i < MAXPLAYERS; i++) {
        // (ID24's resetting exits: everyone starts over, with a pistol.)
        if (G_Session().playeringame[i] && (players[i].playerstate == PST_DEAD || g_resetInventory))
            players[i].playerstate = PST_REBORN;
        memset(players[i].frags, 0, sizeof(players[i].frags));
    }
    g_resetInventory = false;

    P_SetupLevel(G_Session().gameepisode, G_Session().gamemap, 0, G_Session().gameskill);
    g_startCheatsDue = true;
    G_EditSession().displayplayer = G_EditSession().consoleplayer; // view the guy you are playing
    G_DemoLevelStarted();
    G_EditSession().gameaction = ga_nothing;
    Z_CheckHeap();
    I_FlushLog(); // loading is done: nothing is waiting on time here

    // clear cmd building stuff
    memset(gamekeydown, 0, sizeof(gamekeydown));
    joyxmove = joyymove = 0;
    mousex = mousey = 0;
    sendpause = sendsave = G_EditSession().paused = false;
    memset(mousearray, 0, sizeof(mousearray));
    memset(joyarray, 0, sizeof(joyarray));
}


//
// G_Responder
// Get info needed to make ticcmd_ts for the players.
//
boolean G_Responder(event_t* ev)
{
    // allow spy mode changes even during the demo
    if (G_Session().gamestate == GS_LEVEL && ev->type == ev_keydown && ev->data1 == KEY_F12 &&
        (G_SingleDemo() || !G_Session().deathmatch)) {
        // spy mode
        do {
            G_EditSession().displayplayer++;
            if (G_Session().displayplayer == MAXPLAYERS)
                G_EditSession().displayplayer = 0;
        } while (!G_Session().playeringame[G_Session().displayplayer] &&
                 G_Session().displayplayer != G_Session().consoleplayer);
        return true;
    }

    // any other key pops up menu if in demos
    if (G_Session().gameaction == ga_nothing && !G_SingleDemo() &&
        (G_DemoPlayback() || G_Session().gamestate == GS_DEMOSCREEN)) {
        if (ev->type == ev_keydown || (ev->type == ev_mouse && ev->data1) ||
            (ev->type == ev_joystick && ev->data1)) {
            M_StartControlPanel();
            return true;
        }
        return false;
    }

    if (G_Session().gamestate == GS_LEVEL) {
        if (HU_Responder(ev))
            return true; // chat ate the event
        if (ST_Responder(ev))
            return true; // status window ate it
        if (AM_Responder(ev))
            return true; // automap ate it
    }

    if (G_Session().gamestate == GS_FINALE) {
        if (F_Responder(ev))
            return true; // finale ate the event
    }

    switch (ev->type) {
    case ev_keydown:
        if (ev->data1 == KEY_PAUSE) {
            sendpause = true;
            return true;
        }
        if (ev->data1 < NUMKEYS)
            gamekeydown[ev->data1] = true;
        return true; // eat key down events

    case ev_keyup:
        if (ev->data1 < NUMKEYS)
            gamekeydown[ev->data1] = false;
        return false; // always let key up events filter down

    case ev_mouse:
        mousebuttons[0] = ev->data1 & 1;
        mousebuttons[1] = ev->data1 & 2;
        mousebuttons[2] = ev->data1 & 4;
        mousex = ev->data2 * (M_Settings().mouseSensitivity + 5) / 10;
        mousey = ev->data3 * (M_Settings().mouseSensitivity + 5) / 10;
        return true; // eat events

    case ev_joystick:
        joybuttons[0] = ev->data1 & 1;
        joybuttons[1] = ev->data1 & 2;
        joybuttons[2] = ev->data1 & 4;
        joybuttons[3] = ev->data1 & 8;
        joyxmove = ev->data2;
        joyymove = ev->data3;
        return true; // eat events

    default:
        break;
    }

    return false;
}


//
// G_Ticker
// Make ticcmd_ts for the players.
//
void G_Ticker()
{
    const MemScope owner(MemOwner::Play); // (a level loaded here: its own)
    PerfScope perf(PerfSection::Game);
    PERF_Tic();
    int i;
    int buf;
    ticcmd_t* cmd;

    // do player reborns if needed
    for (i = 0; i < MAXPLAYERS; i++)
        if (G_Session().playeringame[i] && players[i].playerstate == PST_REBORN)
            G_DoReborn(i);
    G_HardcoreTicker(); // (a run's player dead: its save gone)

    // do things to change the game state
    while (G_Session().gameaction != ga_nothing) {
        switch (G_Session().gameaction) {
        case ga_loadlevel:
            // Respawning (the level from scratch): the death's screen, as
            // shown (its 3D view, the status bar, the messages), melts away
            // onto the loading wheel while the level loads; Doom's own wipe
            // then melts the level in.
            I_BusyBegin(BusyLook::Melt);
            G_DoLoadLevel();
            I_BusyEnd();
            break;
        case ga_newgame:
            G_DoNewGame();
            break;
        case ga_loadgame:
            G_DoLoadGame();
            break;
        case ga_savegame:
            G_DoSaveGame();
            break;
        case ga_playdemo:
            G_DoPlayDemo();
            break;
        case ga_completed:
            G_DoCompleted();
            break;
        case ga_victory:
            F_StartFinale();
            break;
        case ga_worlddone:
            G_DoWorldDone();
            break;
        case ga_screenshot:
            M_ScreenShot();
            G_EditSession().gameaction = ga_nothing;
            break;
        case ga_nothing:
            break;
        }
    }

    if (g_startCheatsDue && G_Session().gamestate == GS_LEVEL) {
        g_startCheatsDue = false;
        G_GiveStartCheats();
    }

    // get commands, check consistancy,
    // and build new consistancy check
    buf = (G_Session().gametic / D_Net().ticdup) % BACKUPTICS;

    for (i = 0; i < MAXPLAYERS; i++) {
        if (G_Session().playeringame[i]) {
            cmd = &players[i].cmd;

            memcpy(cmd, &D_Net().netcmds[i][buf], sizeof(ticcmd_t));

            G_DemoTiccmd(cmd);

            // check for turbo cheats
            if (cmd->forwardmove > TURBOTHRESHOLD && !(G_Session().gametic & 31) &&
                ((G_Session().gametic >> 5) & 3) == i) {
                static char turbomessage[80];
                PER_GAME(turbomessage);
                snprintf(turbomessage, sizeof(turbomessage), "%s is turbo!", player_names[i]);
                players[G_Session().consoleplayer].message = turbomessage;
            }

            if (G_Session().netgame && !G_NetDemo() && !(G_Session().gametic % D_Net().ticdup)) {
                if (G_Session().gametic > BACKUPTICS && consistancy[i][buf] != cmd->consistancy) {
                    I_Error("consistency failure (%i should be %i): player %d, tic %d",
                            cmd->consistancy, consistancy[i][buf], i + 1, G_Session().gametic);
                }
                if (players[i].mo)
                    consistancy[i][buf] = players[i].mo->x;
                else
                    consistancy[i][buf] = M_RandomIndex();
            }
        }
    }

    // check for special buttons
    for (i = 0; i < MAXPLAYERS; i++) {
        if (G_Session().playeringame[i]) {
            if (players[i].cmd.buttons & BT_SPECIAL) {
                switch (players[i].cmd.buttons & BT_SPECIALMASK) {
                case BTS_PAUSE:
                    G_EditSession().paused ^= 1;
                    if (G_Session().paused)
                        S_PauseSound();
                    else
                        S_ResumeSound();
                    break;

                case BTS_SAVEGAME:
                    if (!savedescription[0])
                        std::snprintf(savedescription, sizeof(savedescription), "%s", "NET GAME");
                    savegameslot = (players[i].cmd.buttons & BTS_SAVEMASK) >> BTS_SAVESHIFT;
                    G_EditSession().gameaction = ga_savegame;
                    break;
                }
            }
        }
    }

    // do main actions
    switch (G_Session().gamestate) {
    case GS_LEVEL:
        P_Ticker();
        ST_Ticker();
        AM_Ticker();
        HU_Ticker();
        break;

    case GS_INTERMISSION:
        WI_Ticker();
        break;

    case GS_FINALE:
        F_Ticker();
        break;

    case GS_DEMOSCREEN:
        D_PageTicker();
        break;
    }

    SL_Tick();
}


//
// G_PlayerFinishLevel
// Can when a player completes a level.
//
static void G_PlayerFinishLevel(int player)
{
    player_t* p;

    p = &players[player];

    memset(p->powers, 0, sizeof(p->powers));
    memset(p->cards, 0, sizeof(p->cards));
    p->mo->flags &= ~MF_SHADOW; // cancel invisibility
    p->extralight = 0;          // cancel gun flashes
    p->fixedcolormap = 0;       // cancel ir gogles
    p->damagecount = 0;         // no palette changes
    p->bonuscount = 0;
}


//
// G_PlayerReborn
// Called after a player dies
// almost everything is cleared and initialized
//
void G_PlayerReborn(int player)
{
    player_t* p;
    int i;
    int frags[MAXPLAYERS];
    int killcount;
    int itemcount;
    int secretcount;

    memcpy(frags, players[player].frags, sizeof(frags));
    killcount = players[player].killcount;
    itemcount = players[player].itemcount;
    secretcount = players[player].secretcount;

    p = &players[player];
    memset(p, 0, sizeof(*p));

    memcpy(players[player].frags, frags, sizeof(players[player].frags));
    players[player].killcount = killcount;
    players[player].itemcount = itemcount;
    players[player].secretcount = secretcount;

    p->usedown = p->attackdown = true; // don't do anything immediately
    p->playerstate = PST_LIVE;
    p->health = DEH_Misc().initialHealth;
    p->readyweapon = p->pendingweapon = wp_pistol;
    p->weaponowned[wp_fist] = true;
    p->weaponowned[wp_pistol] = true;
    p->ammo[am_clip] = DEH_Misc().initialBullets;

    for (i = 0; i < NUMAMMO; i++)
        p->maxammo[i] = maxammo[i];
}

//
// G_CheckSpot
// Returns false if the player cannot be respawned
// at the given mapthing_t spot
// because something is occupying it
//
void P_SpawnPlayer(const mapthing_t* mthing);

static boolean G_CheckSpot(int playernum, const mapthing_t* mthing)
{
    fixed_t x;
    fixed_t y;
    subsector_t* ss;
    unsigned an;
    mobj_t* mo;
    int i;

    if (!players[playernum].mo) {
        // first spawn of level, before corpses
        // (A player not in the game has no body: a network game continuing
        // a save puts in one it had not.)
        for (i = 0; i < playernum; i++)
            if (players[i].mo && players[i].mo->x == mthing->x << FRACBITS &&
                players[i].mo->y == mthing->y << FRACBITS)
                return false;
        return true;
    }

    x = mthing->x << FRACBITS;
    y = mthing->y << FRACBITS;

    if (!P_CheckPosition(players[playernum].mo, x, y))
        return false;

    // flush an old corpse if needed
    if (bodyqueslot >= BODYQUESIZE)
        P_RemoveMobj(bodyque[bodyqueslot % BODYQUESIZE]);
    bodyque[bodyqueslot % BODYQUESIZE] = players[playernum].mo;
    bodyqueslot++;

    // spawn a teleport fog
    ss = R_PointInSubsector(x, y);
    // The fog's place, ahead of the spot. Vanilla's sum overflows for a
    // spot facing 180 degrees or more, reading before the sine table: what
    // it found there (the tangent table, before it in vanilla's memory) is
    // read here as Chocolate Doom does, so the fog lands as theirs.
    an = (static_cast<unsigned>(ANG45) >> ANGLETOFINESHIFT) *
         static_cast<unsigned>(mthing->angle / 45);
    fixed_t xa = 0;
    fixed_t ya = 0;
    switch (an) {
    case 4096: // (-4096)
        xa = finetangent[2048];
        ya = finetangent[0];
        break;
    case 5120: // (-3072)
        xa = finetangent[3072];
        ya = finetangent[1024];
        break;
    case 6144: // (-2048)
        xa = finesine[0];
        ya = finetangent[2048];
        break;
    case 7168: // (-1024)
        xa = finesine[1024];
        ya = finetangent[3072];
        break;
    case 0:
    case 1024:
    case 2048:
    case 3072:
        xa = finecosine[an];
        ya = finesine[an];
        break;
    default:
        // (A spot facing an angle not a multiple of 45, or below zero:
        // vanilla's read is anyone's guess; ahead of it, as meant.)
        an = (static_cast<angle_t>(ANG45) * static_cast<unsigned>(mthing->angle / 45)) >>
             ANGLETOFINESHIFT;
        xa = finecosine[an & FINEMASK];
        ya = finesine[an & FINEMASK];
        break;
    }

    mo = P_SpawnMobj(x + 20 * xa, y + 20 * ya, ss->sector->floorheight, MT_TFOG);

    if (players[G_Session().consoleplayer].viewz != 1)
        S_StartSound(mo, sfx_telept); // don't start sound on first frame

    return true;
}


//
// G_DeathMatchSpawnPlayer
// Spawns a player at one of the random death match spots
// called at level load and each death
//
void G_DeathMatchSpawnPlayer(int playernum)
{
    int i, j;
    int selections;

    selections = P_LevelState().deathmatch_p - P_LevelState().deathmatchstarts;
    if (selections < 4)
        I_Error("Only %i deathmatch spots, 4 required", selections);

    for (j = 0; j < 20; j++) {
        i = P_Random() % selections;
        if (G_CheckSpot(playernum, &P_LevelState().deathmatchstarts[i])) {
            P_EditLevelState().deathmatchstarts[i].type = playernum + 1;
            P_SpawnPlayer(&P_LevelState().deathmatchstarts[i]);
            return;
        }
    }

    // no good spot, so the player will probably get stuck
    P_SpawnPlayer(&P_LevelState().playerstarts[playernum]);
}

//
// G_DoReborn
//
static void G_DoReborn(int playernum)
{
    int i;

    if (!G_Session().netgame) {
        // (HARDCORE: the run over, the title screen; not the level again.)
        if (G_HardcoreRebornEnds())
            return;
        // reload the level from scratch
        G_EditSession().gameaction = ga_loadlevel;
    } else {
        // respawn at the start

        // first dissasociate the corpse
        players[playernum].mo->player = nullptr;
        P_ThingsChanged();

        // spawn at random spot if in death match
        if (G_Session().deathmatch) {
            G_DeathMatchSpawnPlayer(playernum);
            return;
        }

        if (G_CheckSpot(playernum, &P_LevelState().playerstarts[playernum])) {
            P_SpawnPlayer(&P_LevelState().playerstarts[playernum]);
            return;
        }

        // try to spawn at one of the other players spots
        for (i = 0; i < MAXPLAYERS; i++) {
            if (G_CheckSpot(playernum, &P_LevelState().playerstarts[i])) {
                P_EditLevelState().playerstarts[i].type = playernum + 1; // fake as other player
                P_SpawnPlayer(&P_LevelState().playerstarts[i]);
                P_EditLevelState().playerstarts[i].type = i + 1; // restore
                return;
            }
            // he's going to be inside something.  Too bad.
        }
        P_SpawnPlayer(&P_LevelState().playerstarts[playernum]);
    }
}

// A network game continuing a save: a player the save had not, put in new
// (its start, else another free one, else its own regardless; a deathmatch
// spot in deathmatch), as one reborn is but without a corpse to leave.
static void G_PutInPlayer(int playernum)
{
    players[playernum] = player_t{};
    players[playernum].playerstate = PST_REBORN;
    G_EditSession().playeringame[playernum] = true;
    if (G_Session().deathmatch) {
        G_DeathMatchSpawnPlayer(playernum);
        return;
    }
    // (A map without this player's start: player 1's, as this player's.)
    mapthing_t start = P_LevelState().playerstarts[playernum];
    if (start.type == 0)
        start = P_LevelState().playerstarts[0];
    start.type = static_cast<short>(playernum + 1);
    for (int i = -1; i < MAXPLAYERS; i++) {
        mapthing_t spot = i < 0 ? start : P_LevelState().playerstarts[i];
        if (spot.type == 0)
            continue;
        spot.type = static_cast<short>(playernum + 1);
        if (G_CheckSpot(playernum, &spot)) {
            P_SpawnPlayer(&spot);
            return;
        }
    }
    P_SpawnPlayer(&start);
}


void G_ScreenShot()
{
    G_EditSession().gameaction = ga_screenshot;
}


// DOOM Par Times
// Episodes 4 on have none of their own; DEHACKED ([PARS]) may set them.
static int pars[10][10] = {{0},
                           {0, 30, 75, 120, 90, 165, 180, 180, 30, 165},
                           {0, 90, 90, 90, 120, 90, 360, 240, 30, 170},
                           {0, 90, 45, 90, 150, 90, 90, 165, 30, 135}};

// DOOM II Par Times
static int cpars[32] = {
    30,  90,  120, 120, 90,  150, 120, 120, 270, 90,  //  1-10
    210, 150, 150, 150, 210, 150, 420, 150, 210, 150, // 11-20
    240, 150, 180, 150, 150, 300, 330, 420, 300, 180, // 21-30
    120, 30                                           // 31-32
};

int* DEH_EditPar(int episode, int map)
{
    if (episode < 1 || episode > 9 || map < 1 || map > 9)
        return nullptr;
    return &pars[episode][map];
}

int* DEH_EditCommercialPar(int map)
{
    if (map < 1 || map > 32)
        return nullptr;
    return &cpars[map - 1];
}


//
// G_DoCompleted
//
static boolean secretexit;

// The BFG Edition's DOOM II, its own levels played: MAP33 (Betray) is
// reached from MAP02's secret exit (DMENUPIC, MAP02 and MAP33 all the
// game's own, not a pack's).
static bool G_HasBetray()
{
    if (D_Game().gamemission != doom2)
        return false;
    for (const char* name : {"DMENUPIC", "MAP02", "MAP33"}) {
        const int lump = W_CheckNumForName(name);
        if (lump < 0 || lumpinfo[lump].source != 0)
            return false;
    }
    return true;
}

bool G_SecretExit()
{
    return secretexit;
}

void G_ExitLevelResettingInventory(bool secret)
{
    g_resetInventory = true;
    if (secret)
        G_SecretExitLevel();
    else
        G_ExitLevel();
}

void G_ExitLevel()
{
    secretexit = false;
    G_EditSession().gameaction = ga_completed;
}

// Here's for the german edition.
void G_SecretExitLevel()
{
    // IF NO WOLF3D LEVELS, NO SECRET EXIT!
    if ((D_Game().gamemode == commercial) && (W_CheckNumForName("map31") < 0))
        secretexit = false;
    else
        secretexit = true;
    G_EditSession().gameaction = ga_completed;
}

namespace {
std::vector<std::pair<int, int>> g_visitedMaps; // episode, map: finished this game
} // namespace

bool G_MapVisited(int map)
{
    return std::any_of(g_visitedMaps.begin(), g_visitedMaps.end(),
                       [map](const std::pair<int, int>& v) { return v.second == map; });
}

static void G_DoCompleted()
{
    int i;

    G_EditSession().gameaction = ga_nothing;
    if (G_DemoPlayback()) {
        // (A demo's level times, as speedrun archives give them: tics, and
        // seconds to the nearest hundredth.)
        const int tics = P_LevelState().leveltime;
        const int hundredths = (tics * 100 + 17) / 35;
        char map[8];
        if (D_Game().gamemode == commercial)
            std::snprintf(map, sizeof(map), "MAP%02d", G_Session().gamemap);
        else
            std::snprintf(map, sizeof(map), "E%dM%d", G_Session().gameepisode, G_Session().gamemap);
        I_Printf("demo: %s finished at %d tics (%d:%02d.%02d)\n", map, tics, hundredths / 6000,
                 hundredths / 100 % 60, hundredths % 100);
    }
    const std::pair<int, int> finished{G_Session().gameepisode, G_Session().gamemap};
    if (std::find(g_visitedMaps.begin(), g_visitedMaps.end(), finished) == g_visitedMaps.end())
        g_visitedMaps.push_back(finished);
    // (Left by its exit, normal or secret.)
    if (G_LevelsCount())
        DR_Finished(G_Session().gameskill, G_MapName(G_Session().gameepisode, G_Session().gamemap));
    if (G_HardcoreLevelsCount())
        DR_Finished(G_Session().gameskill, G_MapName(G_Session().gameepisode, G_Session().gamemap),
                    RecordKind::Hardcore);

    for (i = 0; i < MAXPLAYERS; i++)
        if (G_Session().playeringame[i])
            G_PlayerFinishLevel(i); // take away cards and stuff

    if (AM_Active())
        AM_Stop();

    // UMAPINFO: an ending it asks for (normal exits only), and whether to
    // skip the stats screen before it. ExM8 in Doom skips it by default.
    const MapInfo* info = G_MapInfo(G_Session().gameepisode, G_Session().gamemap);
    const MapEnding ending = secretexit ? MapEnding::None : G_MapEnding(info);
    const bool infoEnds = ending != MapEnding::Default && ending != MapEnding::None;
    if (infoEnds && info->noIntermission == 1) {
        G_EditSession().gameaction = ga_victory;
        return;
    }

    if (D_Game().gamemode != commercial) {
        // The episode's end, unless UMAPINFO says the game goes on (or
        // wants the stats screen first).
        if (G_Session().gamemap == 8 && ending != MapEnding::None &&
            !(info && info->noIntermission == 0) && !(info && !info->next.empty() && !infoEnds)) {
            G_EditSession().gameaction = ga_victory;
            return;
        }
        if (G_Session().gamemap == 9) {
            // exit secret level
            for (i = 0; i < MAXPLAYERS; i++)
                players[i].didsecret = true;
        }
    }


    G_EditSession().wminfo.didsecret = players[G_EditSession().consoleplayer].didsecret;
    G_EditSession().wminfo.epsd = G_EditSession().gameepisode - 1;
    G_EditSession().wminfo.nextep = G_EditSession().wminfo.epsd;
    G_EditSession().wminfo.last = G_EditSession().gamemap - 1;

    // UMAPINFO's next map; a map with a record and no nextsecret leaves
    // by its secret exit to its normal next map.
    std::string nextName;
    if (info)
        nextName = secretexit && !info->nextSecret.empty() ? info->nextSecret : info->next;
    const boolean secret = secretexit && !(info && info->nextSecret.empty());
    int nextEpisode = 0;
    int nextMap = 0;
    if (!nextName.empty() && G_ParseMapName(nextName, nextEpisode, nextMap)) {
        G_EditSession().wminfo.nextep = D_Game().gamemode == commercial ? 0 : nextEpisode - 1;
        G_EditSession().wminfo.next = nextMap - 1;
    } else if (D_Game().gamemode == commercial) {
        // wminfo.next is 0 biased, unlike gamemap. (The BFG Edition's
        // MAP33, Betray: by MAP02's secret exit, then on to MAP03.)
        if (secret && G_Session().gamemap == 2 && G_HasBetray())
            G_EditSession().wminfo.next = 32;
        else if (G_Session().gamemap == 33 && G_HasBetray())
            G_EditSession().wminfo.next = 2;
        else if (secret)
            switch (G_Session().gamemap) {
            case 15:
                G_EditSession().wminfo.next = 30;
                break;
            case 31:
                G_EditSession().wminfo.next = 31;
                break;
            default: // a secret exit elsewhere (a mod): the next map
                G_EditSession().wminfo.next = G_EditSession().gamemap;
                break;
            }
        else
            switch (G_Session().gamemap) {
            case 31:
            case 32:
                G_EditSession().wminfo.next = 15;
                break;
            default:
                G_EditSession().wminfo.next = G_EditSession().gamemap;
            }
    } else {
        if (secret)
            G_EditSession().wminfo.next = 8; // go to secret level
        else if (G_Session().gamemap == 9) {
            // returning from secret level
            switch (G_Session().gameepisode) {
            case 1:
                G_EditSession().wminfo.next = 3;
                break;
            case 2:
                G_EditSession().wminfo.next = 5;
                break;
            case 3:
                G_EditSession().wminfo.next = 6;
                break;
            case 4:
                G_EditSession().wminfo.next = 2;
                break;
            default:
                G_EditSession().wminfo.next = G_EditSession().gamemap; // past the original ones
                break;
            }
        } else
            G_EditSession().wminfo.next = G_EditSession().gamemap; // go to next level
    }
    G_EditSession().wminfo.lastinfo = info;
    G_EditSession().wminfo.nextinfo =
        G_MapInfo(G_Session().wminfo.nextep + 1, G_Session().wminfo.next + 1);
    G_EditSession().wminfo.ending = infoEnds;

    G_EditSession().wminfo.maxkills = P_LevelState().totalkills;
    G_EditSession().wminfo.maxitems = P_LevelState().totalitems;
    G_EditSession().wminfo.maxsecret = P_LevelState().totalsecret;
    G_EditSession().wminfo.maxfrags = 0;
    const int map = G_Session().gamemap;
    const int episode = G_Session().gameepisode;
    if (info && info->parTime > 0)
        G_EditSession().wminfo.partime = 35 * info->parTime;
    else if (D_Game().gamemode == commercial)
        G_EditSession().wminfo.partime = map >= 1 && map <= 32 ? 35 * cpars[map - 1] : 0;
    else
        G_EditSession().wminfo.partime =
            episode >= 1 && episode <= 9 && map >= 1 && map <= 9 ? 35 * pars[episode][map] : 0;
    G_EditSession().wminfo.pnum = G_EditSession().consoleplayer;

    for (i = 0; i < MAXPLAYERS; i++) {
        G_EditSession().wminfo.plyr[i].in = G_EditSession().playeringame[i];
        G_EditSession().wminfo.plyr[i].skills = players[i].killcount;
        G_EditSession().wminfo.plyr[i].sitems = players[i].itemcount;
        G_EditSession().wminfo.plyr[i].ssecret = players[i].secretcount;
        G_EditSession().wminfo.plyr[i].stime = P_LevelState().leveltime;
        memcpy(G_EditSession().wminfo.plyr[i].frags, players[i].frags,
               sizeof(G_Session().wminfo.plyr[i].frags));
    }

    G_EditSession().gamestate = GS_INTERMISSION;
    G_EditSession().viewactive = false;
    AM_Hide();

    if (statcopy)
        memcpy(statcopy, &G_Session().wminfo, sizeof(G_Session().wminfo));

    WI_Start(&G_EditSession().wminfo);
}


//
// G_WorldDone
//
void G_WorldDone()
{
    G_EditSession().gameaction = ga_worlddone;

    if (secretexit)
        players[G_Session().consoleplayer].didsecret = true;

    // UMAPINFO: its story after the map, its ending, or (cleared) neither;
    // without, the original game's.
    if (const MapInfo* info = G_MapInfo(G_Session().gameepisode, G_Session().gamemap)) {
        const std::string& text = secretexit ? info->interTextSecret : info->interText;
        const bool cleared = secretexit ? info->interTextSecretClear : info->interTextClear;
        const MapEnding ending = secretexit ? MapEnding::None : G_MapEnding(info);
        if (!text.empty() || (ending != MapEnding::Default && ending != MapEnding::None)) {
            F_StartFinale();
            return;
        }
        if (cleared || ending == MapEnding::None)
            return;
    }

    if (D_Game().gamemode == commercial) {
        switch (G_Session().gamemap) {
        case 15:
        case 31:
            if (!secretexit)
                break;
        case 6:
        case 11:
        case 20:
        case 30:
            F_StartFinale();
            break;
        }
    }
}

static void G_DoWorldDone()
{
    G_EditSession().gamestate = GS_LEVEL;
    G_EditSession().gameepisode = G_EditSession().wminfo.nextep + 1;
    G_EditSession().gamemap = G_EditSession().wminfo.next + 1;
    G_DoLoadLevel();
    G_HardcoreLevelStarted(); // (a run: saved as the level starts)
    G_AutoSaveLevelStarted(); // (AUTO SAVE: the same)
    G_EditSession().gameaction = ga_nothing;
    G_EditSession().viewactive = true;
}


//
// G_InitFromSavegame
// Can be called by the startup code or the menu task.
//
void R_ExecuteSetViewSize();

static int loadslot;

void G_LoadGame(int slot)
{
    loadslot = slot;
    G_EditSession().gameaction = ga_loadgame;
}

//
// Save slot descriptions, as shown in the load/save menus. Reading a slot
// can be slow (on the PSP it runs the system Savedata utility), so they are
// read once and then kept up to date as the game saves.
//
static std::string slotdescriptions[kAllSaveSlots];
static boolean slotused[kAllSaveSlots];
static boolean slotsscanned;

boolean G_SaveSlotDescription(int slot, char* out)
{
    if (!slotsscanned) {
        for (int i = 0; i < kAllSaveSlots; i++) {
            std::vector<byte> data;
            slotused[i] = platform::saveStorage().read(i, data) && data.size() >= SAVESTRINGSIZE;
            if (slotused[i])
                slotdescriptions[i].assign(
                    reinterpret_cast<const char*>(data.data()),
                    strnlen(reinterpret_cast<const char*>(data.data()), SAVESTRINGSIZE - 1));
        }
        slotsscanned = true;
    }
    if (slot < 0 || slot >= kAllSaveSlots || !slotused[slot])
        return false;
    strncpy(out, slotdescriptions[slot].c_str(), SAVESTRINGSIZE - 1);
    out[SAVESTRINGSIZE - 1] = 0;
    return true;
}

constexpr auto VERSIONSIZE = 16;


// Save format identifier (the vanilla "version 110" memory dumps are not
// readable by this port): "PSPDOOM save " and the format version, which
// is SaveArchive::kCurrentVersion. Older versions are read too.
static const char kSaveVersion[VERSIONSIZE] = "PSPDOOM save 9";
static const char kSaveVersions[][VERSIONSIZE] = {
    "PSPDOOM save 2", "PSPDOOM save 3", "PSPDOOM save 4", "PSPDOOM save 5",
    "PSPDOOM save 6", "PSPDOOM save 7", "PSPDOOM save 8"};
static_assert(SaveArchive::kCurrentVersion == 9, "update kSaveVersion");

// Serializes everything after the description and version strings.
static void G_SerializeGame(SaveArchive& ar)
{
    GameSession& session = G_EditSession(); // loading sets them
    ar(session.gameskill);
    ar(session.gameepisode);
    ar(session.gamemap);
    ar(session.playeringame);
    ar(P_EditLevelState().leveltime); // loading sets it

    if (ar.loading()) {
        // Load a base level, then replace its state with the saved one.
        const int savedtime = P_LevelState().leveltime;
        G_InitNew(G_Session().gameskill, G_Session().gameepisode, G_Session().gamemap);
        P_EditLevelState().leveltime = savedtime;
    }

    P_SerializePlayers(ar);
    P_SerializeWorld(ar);
    P_SerializeThinkers(ar);
    P_SerializeSpecials(ar);

    // Version 6: the track an ID24 music changer put on ("": the level's).
    if (ar.has(6)) {
        bool loops = true;
        char music[9] = {};
        std::snprintf(music, sizeof(music), "%s", S_LevelMusicChange(loops));
        ar.bytes(music, 8);
        ar(loops);
        music[8] = '\0';
        if (ar.loading() && music[0])
            S_ChangeLevelMusic(music, loops);
    }

    // Version 7: the maps finished since the game started (ID24's
    // intermission animations splat them). (Loading starts the level
    // anew, which empties the list; it is read after.)
    if (ar.has(7)) {
        auto count = static_cast<std::int32_t>(g_visitedMaps.size());
        ar(count);
        if (ar.loading()) {
            g_visitedMaps.clear();
            for (std::int32_t i = 0; i < std::clamp<std::int32_t>(count, 0, 1000); ++i) {
                std::int32_t episode = 0;
                std::int32_t map = 0;
                ar(episode);
                ar(map);
                g_visitedMaps.emplace_back(episode, map);
            }
        } else {
            for (auto& [episode, map] : g_visitedMaps) {
                ar(episode);
                ar(map);
            }
        }
    }

    // Version 8: whether the game's levels count as finished (g_fair: a
    // save of a game with a level chosen or a cheat used does not; one
    // from before: as loading makes it).
    if (ar.has(8)) {
        std::int32_t fair = g_fair ? 1 : 0;
        ar(fair);
        if (ar.loading())
            g_fair = fair != 0;
    }

    std::int32_t marker = 0x1d;
    ar(marker);
    if (marker != 0x1d)
        I_Error("Bad savegame");
}

std::vector<byte> G_SaveGameToBuffer(const char* description)
{
    SaveArchive ar = SaveArchive::forSaving();

    char header[SAVESTRINGSIZE] = {};
    strncpy(header, description, SAVESTRINGSIZE - 1);
    ar.bytes(header, sizeof(header));
    char version[VERSIONSIZE];
    memcpy(version, kSaveVersion, VERSIONSIZE);
    ar.bytes(version, sizeof(version));

    ar.pack(); // (version 9: the rest packed)
    G_SerializeGame(ar);
    return ar.finish();
}

boolean G_LoadGameFromBuffer(const byte* data, size_t size)
{
    if (size < SAVESTRINGSIZE + VERSIONSIZE)
        return false;
    int version = 0;
    if (memcmp(data + SAVESTRINGSIZE, kSaveVersion, VERSIONSIZE) == 0)
        version = SaveArchive::kCurrentVersion;
    for (int v = 0; v < static_cast<int>(std::size(kSaveVersions)); ++v)
        if (memcmp(data + SAVESTRINGSIZE, kSaveVersions[v], VERSIONSIZE) == 0)
            version = 2 + v;
    if (!version)
        return false; // not a save from this port

    SaveArchive ar = SaveArchive::forLoading(data + SAVESTRINGSIZE + VERSIONSIZE,
                                             size - SAVESTRINGSIZE - VERSIONSIZE, version);
    G_SerializeGame(ar);
    return true;
}

// A network game's save (G_LoadNetGame): loaded instead of a slot's.
static std::vector<byte> g_netSave;
static int g_netSavePlayers = 0;
static bool g_netSaveDue = false;

void G_LoadNetGame(const std::vector<byte>& data, int numPlayers)
{
    g_netSave = data;
    g_netSavePlayers = numPlayers;
    g_netSaveDue = true;
    G_EditSession().gameaction = ga_loadgame;
}

int SaveSummary::numPlayers() const
{
    int count = 0;
    for (const bool in : players)
        count += in ? 1 : 0;
    return count;
}

bool G_ReadSaveSummary(const byte* data, std::size_t size, SaveSummary& summary)
{
    // The description and version, then (G_SerializeGame) skill, episode,
    // map and who was in the game, 32 bits each.
    constexpr std::size_t kFields = 3 + MAXPLAYERS;
    if (!data || size < SAVESTRINGSIZE + VERSIONSIZE + 4 * kFields)
        return false;
    const bool packed = memcmp(data + SAVESTRINGSIZE, kSaveVersion, VERSIONSIZE) == 0;
    bool known = packed;
    for (const auto& version : kSaveVersions)
        known = known || memcmp(data + SAVESTRINGSIZE, version, VERSIONSIZE) == 0;
    if (!known)
        return false;
    summary.description.assign(reinterpret_cast<const char*>(data),
                               strnlen(reinterpret_cast<const char*>(data), SAVESTRINGSIZE - 1));
    // (Version 9 on: the fields packed, the start unpacked.)
    byte start[4 * kFields];
    const byte* field = data + SAVESTRINGSIZE + VERSIONSIZE;
    if (packed) {
        if (!SaveArchive::unpackStart(field, size - SAVESTRINGSIZE - VERSIONSIZE, start,
                                      sizeof start))
            return false;
        field = start;
    }
    auto next = [&field] {
        const auto value = static_cast<std::int32_t>(static_cast<std::uint32_t>(field[0]) |
                                                     static_cast<std::uint32_t>(field[1]) << 8 |
                                                     static_cast<std::uint32_t>(field[2]) << 16 |
                                                     static_cast<std::uint32_t>(field[3]) << 24);
        field += 4;
        return static_cast<int>(value);
    };
    summary.skill = next();
    summary.episode = next();
    summary.map = next();
    for (bool& in : summary.players)
        in = next() != 0;
    return true;
}

static void G_DoLoadGame()
{
    G_EditSession().gameaction = ga_nothing;
    G_HardcoreLoading(); // (a run being played: saved first)
    G_DemoGameLoading(); // (RECORD DEMO's: kept, not in it)

    std::vector<byte> data;
    const bool net = g_netSaveDue;
    g_netSaveDue = false;
    if (net)
        data.swap(g_netSave);
    if ((!net && !platform::saveStorage().read(loadslot, data)) ||
        !G_LoadGameFromBuffer(data.data(), data.size())) {
        // (A network game's: every console has the same, and fails alike.)
        if (net)
            I_Error("G_DoLoadGame: the network game's saved game could not be loaded");
        I_Printf("G_DoLoadGame: save slot %d could not be loaded\n", loadslot);
        // Started with -loadgame: there is no level to go back to. Leave the
        // level state now (this tic would otherwise run it), then the title.
        if (G_Session().gamestate == GS_LEVEL && !players[G_Session().consoleplayer].mo) {
            D_StartTitle();
            D_DoAdvanceDemo(); // pick the first title page before it is drawn
        }
        return;
    }

    g_startCheatsDue = true; // (given again: the save's player has its own)
    G_HardcoreLoaded(net ? -1 : loadslot);

    // A network game's: its players the save had not are put in (every
    // console the same, at the same tic). One it had beyond them is not in
    // this game: it leaves at the first tic (d_net).
    if (net)
        I_Printf("G_DoLoadGame: the network game's saved game loaded (%s, level time %d)\n",
                 G_MapName(D_Game().gamemode == commercial ? 1 : G_Session().gameepisode,
                           G_Session().gamemap)
                     .c_str(),
                 P_LevelState().leveltime);
    if (net)
        for (int i = 0; i < g_netSavePlayers && i < MAXPLAYERS; ++i)
            if (!G_Session().playeringame[i]) {
                I_Printf("G_DoLoadGame: player %d was not in the saved game: put in at a start\n",
                         i + 1);
                G_PutInPlayer(i);
            }

    if (R_View().setsizeneeded)
        R_ExecuteSetViewSize();

    // draw the pattern into the back screen
    R_FillBackScreen();
}


//
// G_SaveGame
// Called by the menu task.
// Description is a 24 byte text string
//
void G_SaveGame(int slot, const char* description)
{
    savegameslot = slot;
    std::snprintf(savedescription, sizeof(savedescription), "%s", description);
    sendsave = true;
}

void G_SaveNow(int slot, const char* description)
{
    savegameslot = slot;
    std::snprintf(savedescription, sizeof(savedescription), "%s", description);
    G_DoSaveGame();
}

void G_SaveSlotEmptied(int slot)
{
    if (slot >= 0 && slot < kAllSaveSlots) {
        slotused[slot] = false;
        slotdescriptions[slot].clear();
    }
}

int G_TitleLump()
{
    const int lump = W_CheckNumForName("TITLEPIC");
    return lump >= 0 ? lump : W_CheckNumForName("INTERPIC");
}

// The game's title screen (G_TitleLump), in RGB: the picture of its saves in
// the system's save browser.
static const std::vector<byte>& G_TitlePicture()
{
    static std::vector<byte> rgb;
    PER_GAME(rgb);
    if (!rgb.empty())
        return rgb;
    const int lump = G_TitleLump();
    if (lump < 0)
        return rgb;
    // The classic screen's picture: of a widescreen one (the 2024
    // re-release's), the middle.
    std::vector<byte> indexed(ORIGWIDTH * SCREENHEIGHT, 0);
    if (W_LumpLength(lump) == ORIGWIDTH * SCREENHEIGHT) {
        W_ReadLump(lump, indexed.data()); // a raw screen
    } else {
        const auto* patch = W_CacheLumpNumAs<patch_t>(lump, PU_CACHE);
        const int first = std::max(0, (SHORT(patch->width) - ORIGWIDTH) / 2);
        const int width = std::min<int>(SHORT(patch->width) - first, ORIGWIDTH);
        for (int x = 0; x < width; ++x)
            for (const column_t* column = patch->column(first + x); !column->isEnd();
                 column = column->next())
                for (int k = 0; k < column->length; ++k) {
                    const int y = column->topdelta + k;
                    if (y < SCREENHEIGHT)
                        indexed[static_cast<std::size_t>(y) * ORIGWIDTH + x] = column->pixels()[k];
                }
    }
    const byte* palette = W_CacheLumpNameAs<byte>("PLAYPAL", PU_CACHE);
    rgb.resize(indexed.size() * 3);
    for (std::size_t i = 0; i < indexed.size(); ++i)
        for (int c = 0; c < 3; ++c)
            rgb[i * 3 + c] = palette[indexed[i] * 3 + c];
    return rgb;
}

static void G_DoSaveGame()
{
    const std::vector<byte> data = G_SaveGameToBuffer(savedescription);

    // Labels for the system's save browser: the player's name for the save,
    // and where in the game it was made.
    char where[64];
    if (D_Game().gamemode == commercial)
        snprintf(where, sizeof(where), "MAP%02d", G_Session().gamemap);
    else
        snprintf(where, sizeof(where), "E%dM%d", G_Session().gameepisode, G_Session().gamemap);
    const int seconds = P_LevelState().leveltime / TICRATE;
    char detail[128];
    snprintf(detail, sizeof(detail), "%s, %d:%02d into the level", where, seconds / 60,
             seconds % 60);

    platform::SaveStorage::Labels labels{savedescription, detail};
    labels.picture = &G_TitlePicture();
    labels.pictureWidth = ORIGWIDTH;
    labels.pictureHeight = SCREENHEIGHT;
    const boolean ok = platform::saveStorage().write(savegameslot, data, labels);
    I_Printf("G_DoSaveGame: slot %d, \"%s\"%s (level time %d)\n", savegameslot, savedescription,
             ok ? "" : ": NOT SAVED", P_LevelState().leveltime);
    if (ok && savegameslot >= 0 && savegameslot < kAllSaveSlots) {
        slotused[savegameslot] = true;
        slotdescriptions[savegameslot] = savedescription;
    }

    G_EditSession().gameaction = ga_nothing;
    savedescription[0] = 0;
    players[G_Session().consoleplayer].message = ok ? GGSAVED : "Could not save the game";

    // draw the pattern into the back screen
    R_FillBackScreen();
}


//
// G_InitNew
// Can be called by the startup code or the menu task,
// consoleplayer, displayplayer, playeringame[] should be set.
//
static skill_t d_skill;
static int d_episode;
static int d_map;

void G_DeferedInitNew(skill_t skill, int episode, int map)
{
    d_skill = skill;
    d_episode = episode;
    d_map = map;
    G_EditSession().gameaction = ga_newgame;
}


static void G_DoNewGame()
{
    G_HardcoreNewGame(); // (HARDCORE's: chosen, or not)
    G_StopDemoPlayback();
    G_EditSession().netgame = false;
    G_EditSession().deathmatch = false;
    G_EditSession().playeringame[1] = G_EditSession().playeringame[2] =
        G_EditSession().playeringame[3] = false;
    D_EditOptions().respawnparm = false;
    D_EditOptions().fastparm = false;
    D_EditOptions().nomonsters = false;
    G_EditSession().consoleplayer = 0;
    G_InitNew(d_skill, d_episode, d_map);
    G_DemoNewGame(); // (RECORD DEMO's starts here; another ends it)
    G_EditSession().gameaction = ga_nothing;
}

// The sky texture to be used instead of the F_SKY1 dummy.


void G_InitNew(skill_t skill, int episode, int map)
{
    int i;

    g_visitedMaps.clear();
    g_fair = g_nextFair;
    g_nextFair = true;

    if (G_Session().paused) {
        G_EditSession().paused = false;
        S_ResumeSound();
    }


    if (skill > sk_nightmare)
        skill = sk_nightmare;


    // This was quite messy with SPECIAL and commented parts.
    // Supposedly hacks to make the latest edition work.
    // It might not work properly.
    if (episode < 1)
        episode = 1;
    if (map < 1)
        map = 1;

    // A map the loaded WADs have is played as asked: UMAPINFO episodes and
    // maps go past the original numbering (SIGIL's E5M1). Otherwise the
    // original limits apply.
    if (W_CheckNumForName(G_MapName(episode, map).c_str()) < 0) {
        if (D_Game().gamemode == retail) {
            if (episode > 4)
                episode = 4;
        } else if (D_Game().gamemode == shareware) {
            if (episode > 1)
                episode = 1; // only start episode 1 on shareware
        } else {
            if (episode > 3)
                episode = 3;
        }

        if ((map > 9) && (D_Game().gamemode != commercial))
            map = 9;
    }

    M_ClearRandom();

    if (skill == sk_nightmare || D_Options().respawnparm)
        G_EditSession().respawnmonsters = true;
    else
        G_EditSession().respawnmonsters = false;

    // (As in vanilla, -fast applies again on each new game.)
    if (D_Options().fastparm || (skill == sk_nightmare && G_Session().gameskill != sk_nightmare))
        P_FastMonsters();
    else if (skill != sk_nightmare && G_Session().gameskill == sk_nightmare)
        P_NormalMonsters();


    // force players to be initialized upon first level load
    for (i = 0; i < MAXPLAYERS; i++)
        players[i].playerstate = PST_REBORN;

    G_EditSession().usergame = true; // will be set false if a demo
    G_EditSession().paused = false;
    G_StopDemoPlayback();
    AM_Hide();
    G_EditSession().viewactive = true;
    G_EditSession().gameepisode = episode;
    G_EditSession().gamemap = map;
    G_EditSession().gameskill = skill;

    G_EditSession().viewactive = true;

    // The sky is set as each level loads (G_DoLoadLevel).
    G_DoLoadLevel();
}


// A game's, gone with it (core/per_game.h).
PER_GAME(g_weaponChoice, levelstarttic, mousebuttons, joybuttons, statcopy, mousearray,
         g_visitedMaps, session_internal::g_session, players, joyarray, dclicktime, g_nextFair,
         secretexit, sideSpeeds, bodyqueslot, consistancy, dclickstate, dclicktime2, gamekeydown,
         dclickstate2, g_netSaveDue, savegameslot, slotsscanned, forwardSpeeds, savedescription,
         g_netSavePlayers, g_resetInventory, g_startCheatsDue, slotdescriptions, pars, cpars, d_map,
         g_fair, mousex, mousey, bodyque, d_skill, dclicks, dclicks2, joyxmove, joyymove, loadslot,
         sendsave, slotused, turnheld, d_episode, g_netSave, sendpause);

} // namespace engine
