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
// DESCRIPTION:  Heads-up displays
//
//-----------------------------------------------------------------------------

#include "game/g_mapinfo.h"
#include "core/per_game.h"

#include <string>
#include "game/d_deh.h"
#include "sys/i_net.h"
#include "sys/i_system.h"
#include <algorithm>
#include <cctype>
#include <cstdio>

#include "core/doomdef.h"

#include "core/z_zone.h"

#include "core/m_swap.h"

#include "ui/hu_stuff.h"
#include "render/v_buttons.h"
#include "render/v_video.h"
#include "ui/hud_layout.h"
#include "game/d_perf.h"
#include "ui/m_menu.h"
#include "ui/hu_lib.h"
#include "wad/w_wad.h"

#include "sound/s_sound.h"

#include "core/doomstat.h"

// Data.
#include "core/dstrings.h"
#include "core/sounds.h"
#include "game/m_quickchat.h"
#include "game/m_settings.h"
#include "game/g_session.h"
#include "ui/am_map.h"

namespace engine {


//
// Locally used constants, shortcuts.
//
constexpr auto HU_TITLEX = 0;

constexpr int HU_INPUTTOGGLE = 't';
constexpr auto HU_INPUTX = HU_MSGX;


const char* const player_names[] = {HUSTR_PLRGREEN, HUSTR_PLRINDIGO, HUSTR_PLRBROWN, HUSTR_PLRRED};


static player_t* plr;
static patch_t* hu_font[HU_FONTSIZE];
static hu_textline_t w_title;
static boolean chat_on;
static hu_itext_t w_chat;
static boolean always_off = false;
static char chat_dest[MAXPLAYERS];
static hu_itext_t w_inputbuffer[MAXPLAYERS];

static boolean message_on;
static unsigned messageSerial; // bumped for each message shown
static boolean message_dontfuckwithme;
static boolean message_nottobefuckedwith;

static hu_stext_t w_message;
static int message_counter;


static boolean headsupactive = false;

//
// Builtin map names.
// The actual names can be found in DStrings.h.
//

static const char* mapnames[] = // DOOM shareware/registered/retail (Ultimate) names.
    {

        HUSTR_E1M1, HUSTR_E1M2, HUSTR_E1M3, HUSTR_E1M4, HUSTR_E1M5,
        HUSTR_E1M6, HUSTR_E1M7, HUSTR_E1M8, HUSTR_E1M9,

        HUSTR_E2M1, HUSTR_E2M2, HUSTR_E2M3, HUSTR_E2M4, HUSTR_E2M5,
        HUSTR_E2M6, HUSTR_E2M7, HUSTR_E2M8, HUSTR_E2M9,

        HUSTR_E3M1, HUSTR_E3M2, HUSTR_E3M3, HUSTR_E3M4, HUSTR_E3M5,
        HUSTR_E3M6, HUSTR_E3M7, HUSTR_E3M8, HUSTR_E3M9,

        HUSTR_E4M1, HUSTR_E4M2, HUSTR_E4M3, HUSTR_E4M4, HUSTR_E4M5,
        HUSTR_E4M6, HUSTR_E4M7, HUSTR_E4M8, HUSTR_E4M9,

        "NEWLEVEL", "NEWLEVEL", "NEWLEVEL", "NEWLEVEL", "NEWLEVEL",
        "NEWLEVEL", "NEWLEVEL", "NEWLEVEL", "NEWLEVEL"};

static const char* mapnames2[] = // DOOM 2 map names.
    {HUSTR_1,  HUSTR_2,  HUSTR_3,  HUSTR_4,  HUSTR_5,  HUSTR_6,  HUSTR_7,  HUSTR_8,  HUSTR_9,
     HUSTR_10, HUSTR_11,

     HUSTR_12, HUSTR_13, HUSTR_14, HUSTR_15, HUSTR_16, HUSTR_17, HUSTR_18, HUSTR_19, HUSTR_20,

     HUSTR_21, HUSTR_22, HUSTR_23, HUSTR_24, HUSTR_25, HUSTR_26, HUSTR_27, HUSTR_28, HUSTR_29,
     HUSTR_30, HUSTR_31, HUSTR_32};


static const char* mapnamesp[] = // Plutonia WAD map names.
    {PHUSTR_1,  PHUSTR_2,  PHUSTR_3,  PHUSTR_4,  PHUSTR_5,  PHUSTR_6,
     PHUSTR_7,  PHUSTR_8,  PHUSTR_9,  PHUSTR_10, PHUSTR_11,

     PHUSTR_12, PHUSTR_13, PHUSTR_14, PHUSTR_15, PHUSTR_16, PHUSTR_17,
     PHUSTR_18, PHUSTR_19, PHUSTR_20,

     PHUSTR_21, PHUSTR_22, PHUSTR_23, PHUSTR_24, PHUSTR_25, PHUSTR_26,
     PHUSTR_27, PHUSTR_28, PHUSTR_29, PHUSTR_30, PHUSTR_31, PHUSTR_32};


static const char* mapnamest[] = // TNT WAD map names.
    {THUSTR_1,  THUSTR_2,  THUSTR_3,  THUSTR_4,  THUSTR_5,  THUSTR_6,
     THUSTR_7,  THUSTR_8,  THUSTR_9,  THUSTR_10, THUSTR_11,

     THUSTR_12, THUSTR_13, THUSTR_14, THUSTR_15, THUSTR_16, THUSTR_17,
     THUSTR_18, THUSTR_19, THUSTR_20,

     THUSTR_21, THUSTR_22, THUSTR_23, THUSTR_24, THUSTR_25, THUSTR_26,
     THUSTR_27, THUSTR_28, THUSTR_29, THUSTR_30, THUSTR_31, THUSTR_32};


// The current level's name, from the table for the game being played.
static const char* HU_OriginalLevelName(int episode, int map)
{
    // Maps past the original ones (UMAPINFO, E5M1, MAP33): just the name.
    static std::string beyond;
    PER_GAME(beyond);
    const bool doom1 = D_Game().gamemode != commercial;
    if (doom1 ? episode < 1 || episode > 4 || map < 1 || map > 9 : map < 1 || map > 32) {
        beyond = G_MapName(episode, map);
        return beyond.c_str();
    }

    switch (D_Game().gamemode) {
    case shareware:
    case registered:
    case retail:
        return mapnames[(episode - 1) * 9 + map - 1];

    case commercial:
    default:
        // Final DOOM (Plutonia, TNT) has its own map names.
        if (D_Game().gamemission == pack_plut)
            return mapnamesp[map - 1];
        if (D_Game().gamemission == pack_tnt)
            return mapnamest[map - 1];
        return mapnames2[map - 1];
    }
}

const char* HU_LevelTitle(int episode, int map)
{
    // UMAPINFO: its label (by default the map's name) and level name.
    const MapInfo* info = G_MapInfo(episode, map);
    if (info && !info->levelName.empty()) {
        static std::string title;
        PER_GAME(title);
        title.clear();
        if (!info->labelClear) {
            title = info->label.empty() ? G_MapName(episode, map) : info->label;
            title += ": ";
        }
        title += info->levelName;
        return title.c_str();
    }
    return DEH_String(HU_OriginalLevelName(episode, map));
}

// Where the map title and the chat line go; they depend on the font's height.
static int HU_TITLEY()
{
    return 167 - SHORT(hu_font[0]->height);
}

static int HU_INPUTY()
{
    return HU_MSGY + HU_MSGHEIGHT * (SHORT(hu_font[0]->height) + 1);
}


static const char* shiftxform;

const char french_shiftxform[] = {
    0,    1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  11,  12,  13,  14,  15,
    16,   17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,  30,  31,
    ' ',  '!', '"', '#', '$', '%', '&',
    '"', // shift-'
    '(',  ')', '*', '+',
    '?', // shift-,
    '_', // shift--
    '>', // shift-.
    '?', // shift-/
    '0', // shift-0
    '1', // shift-1
    '2', // shift-2
    '3', // shift-3
    '4', // shift-4
    '5', // shift-5
    '6', // shift-6
    '7', // shift-7
    '8', // shift-8
    '9', // shift-9
    '/',
    '.', // shift-;
    '<',
    '+', // shift-=
    '>',  '?', '@', 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M',
    'N',  'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
    '[', // shift-[
    '!', // shift-backslash - OH MY GOD DOES WATCOM SUCK
    ']', // shift-]
    '"',  '_',
    '\'', // shift-`
    'A',  'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
    'Q',  'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', '{', '|', '}', '~', 127

};

const char english_shiftxform[] = {

    0,    1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  11,  12,  13,  14,  15,
    16,   17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,  30,  31,
    ' ',  '!', '"', '#', '$', '%', '&',
    '"', // shift-'
    '(',  ')', '*', '+',
    '<', // shift-,
    '_', // shift--
    '>', // shift-.
    '?', // shift-/
    ')', // shift-0
    '!', // shift-1
    '@', // shift-2
    '#', // shift-3
    '$', // shift-4
    '%', // shift-5
    '^', // shift-6
    '&', // shift-7
    '*', // shift-8
    '(', // shift-9
    ':',
    ':', // shift-;
    '<',
    '+', // shift-=
    '>',  '?', '@', 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M',
    'N',  'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
    '[', // shift-[
    '!', // shift-backslash - OH MY GOD DOES WATCOM SUCK
    ']', // shift-]
    '"',  '_',
    '\'', // shift-`
    'A',  'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
    'Q',  'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', '{', '|', '}', '~', 127};

static char frenchKeyMap[128] = {
    0,   1,   2,   3,   4,   5,   6,   7,   8,   9,   10,   11,  12,  13,  14,  15,  16,   17,  18,
    19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,   30,  31,  ' ', '!', '"', '#',  '$', '%',
    '&', '%', '(', ')', '*', '+', ';', '-', ':', '!', '0',  '1', '2', '3', '4', '5', '6',  '7', '8',
    '9', ':', 'M', '<', '=', '>', '?', '@', 'Q', 'B', 'C',  'D', 'E', 'F', 'G', 'H', 'I',  'J', 'K',
    'L', ',', 'N', 'O', 'P', 'A', 'R', 'S', 'T', 'U', 'V',  'Z', 'X', 'Y', 'W', '^', '\\', '$', '^',
    '_', '@', 'Q', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I',  'J', 'K', 'L', ',', 'N', 'O',  'P', 'A',
    'R', 'S', 'T', 'U', 'V', 'Z', 'X', 'Y', 'W', '^', '\\', '$', '^', 127};

static char ForeignTranslation(unsigned char ch)
{
    return ch < 128 ? frenchKeyMap[ch] : ch;
}

void HU_Init()
{
    int i;
    int j;
    char buffer[9];

    if (D_Game().language == french)
        shiftxform = french_shiftxform;
    else
        shiftxform = english_shiftxform;

    // load the heads-up font
    j = HU_FONTSTART;
    for (i = 0; i < HU_FONTSIZE; i++) {
        snprintf(buffer, sizeof(buffer), "STCFN%.3d", j++);
        hu_font[i] = W_CacheLumpNameAs<patch_t>(buffer, PU_STATIC);
    }
}

static void HU_Stop()
{
    headsupactive = false;
}

void HU_Start()
{
    int i;
    const char* s;

    if (headsupactive)
        HU_Stop();

    plr = &players[G_Session().consoleplayer];
    message_on = false;
    message_dontfuckwithme = false;
    message_nottobefuckedwith = false;
    chat_on = false;

    // create the message widget
    HUlib_initSText(&w_message, HU_MSGX, HU_MSGY, HU_MSGHEIGHT, hu_font, HU_FONTSTART, &message_on);

    // create the map title widget
    HUlib_initTextLine(&w_title, HU_TITLEX, HU_TITLEY(), hu_font, HU_FONTSTART);

    s = HU_LevelTitle(G_Session().gameepisode, G_Session().gamemap);

    while (*s)
        HUlib_addCharToTextLine(&w_title, *(s++));

    // create the chat widget
    HUlib_initIText(&w_chat, HU_INPUTX, HU_INPUTY(), hu_font, HU_FONTSTART, &chat_on);

    // create the inputbuffer widgets
    for (i = 0; i < MAXPLAYERS; i++)
        HUlib_initIText(&w_inputbuffer[i], 0, 0, nullptr, 0, &always_off);

    headsupactive = true;
}

static void HU_queueChatChar(char c);

// ---------------------------------------------------------------------------
// Quick chat (network games: SELECT held): the chat macros in a list, one
// sent with a press, as no keyboard is at hand. Up/down choose, the button
// that uses (or fires, or SELECT held again) sends, START or SELECT closes.
// ---------------------------------------------------------------------------
namespace {

bool g_quickChat = false;
int g_quickChatItem = 0;

// The quick chat's messages: the player's own, for this game's mode.
const std::vector<std::string>& quickChatList()
{
    return M_QuickChat(G_Session().deathmatch != 0);
}

// The text in the HUD font, buttons too, its left at x.
void drawHudText(int x, int y, const char* text)
{
    for (const char* p = text; *p; ++p) {
        if (V_IsButtonChar(*p)) {
            V_DrawClassicButton(x, y, *p, W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE));
            x += V_ButtonAdvance(*p);
            continue;
        }
        const int i = std::toupper(static_cast<unsigned char>(*p)) - HU_FONTSTART;
        if (*p == ' ' || i < 0 || i >= HU_FONTSIZE) {
            x += 4;
            continue;
        }
        V_DrawPatchDirect(x, y, 0, hu_font[i]);
        x += SHORT(hu_font[i]->width);
    }
}

// The pad button bound to `key` (as text), or none.
std::string buttonFor(int key)
{
    for (int b = 0; b < platform::kPadButtonCount; ++b)
        if (M_Settings().pad_bindings[b] == key)
            return {V_ButtonChar(V_PadButtonGlyph(b))}; // (one character)
    return {};
}

void drawQuickChat()
{
    if (M_MenuActive())
        g_quickChat = false; // (the menu took over)
    if (!g_quickChat)
        return;
    const int step = SHORT(hu_font[0]->height) + 3;
    int y = 30;
    const auto& list = quickChatList();
    drawHudText(12, y, G_Session().deathmatch ? "QUICK CHAT (DEATHMATCH)" : "QUICK CHAT (CO-OP)");
    y += step + 2;
    if (list.empty()) {
        drawHudText(22, y, "NONE: ADD SOME IN THE LAUNCHER");
        y += step;
    }
    for (int i = 0; i < static_cast<int>(list.size()); ++i, y += step) {
        if (i == g_quickChatItem)
            drawHudText(12, y, ">");
        drawHudText(22, y, list[static_cast<std::size_t>(i)].c_str());
    }
    std::string hint = std::string(1, V_ButtonChar(PadGlyph::UpDown)) + " CHOOSE  ";
    const std::string send = buttonFor(M_Settings().key_use);
    if (!send.empty())
        hint += send + " SEND  ";
    hint += std::string(1, V_ButtonChar(PadGlyph::Start)) + " CLOSE";
    drawHudText(12, y + 4, V_OrderHints(hint).c_str());
}

} // namespace

void HU_SendChatMacro(int index)
{
    static char sent[HU_MAXLINELENGTH + 1];
    PER_GAME(sent);
    const auto& list = quickChatList();
    if (index < 0 || index >= static_cast<int>(list.size()))
        return;
    const char* message = list[static_cast<std::size_t>(index)].c_str();
    // To everyone, then the text, then the end of it (one character a tic,
    // in the tic commands, as typed chat goes).
    HU_queueChatChar(HU_BROADCAST);
    for (const char* p = message; *p; ++p)
        HU_queueChatChar(*p);
    HU_queueChatChar(KEY_ENTER);
    // Shown here too, as the others see it: "NAME: ...".
    const char* name = I_NetPlayerName(G_Session().consoleplayer);
    std::snprintf(sent, sizeof(sent), "%s: %s", name ? name : "YOU", message);
    plr->message = sent;
}

void HU_Drawer()
{
    {
        // (The frame's top: where HU_Erase clears them; its left.)
        const V_RowsAt top(V_Rows::Top);
        const V_ColumnsAt left(HUD_Places().textLeft);
        HUlib_drawSText(&w_message);
        HUlib_drawIText(&w_chat);
    }
    if (AM_Active()) {
        // (Over the status bar, at the frame's bottom; its left.)
        const V_RowsAt bottom(V_Rows::Bottom);
        const V_ColumnsAt left(HUD_Places().textLeft);
        HUlib_drawTextLine(&w_title, false);
    }
    const V_RowsAt top(V_Rows::Top);
    drawQuickChat();
}

patch_t* HU_FontChar(int index)
{
    return hu_font[index];
}

bool HU_ChatOn()
{
    return chat_on;
}

void HU_DropMessage()
{
    message_on = false;
    message_counter = 0;
    if (plr)
        plr->message = nullptr;
}

void HU_ShowNextMessage()
{
    message_dontfuckwithme = true;
}

unsigned HU_DisplayKey()
{
    // (The quick chat's list: open, its choice.)
    return (messageSerial << 6 | (g_quickChat ? 1u : 0u) << 5 |
            static_cast<unsigned>(g_quickChatItem) << 1) |
           (message_on ? 1u : 0u);
}

void HU_Erase()
{
    HUlib_eraseSText(&w_message);
    HUlib_eraseIText(&w_chat);
    HUlib_eraseTextLine(&w_title);
}

void HU_Ticker()
{
    int i, rc;
    char c;

    // tick down message counter if message is up
    if (message_counter > 0) {
        --message_counter;
        if (message_counter == 0) {
            message_on = false;
            message_nottobefuckedwith = false;
        }
    }

    if (M_Settings().showMessages || message_dontfuckwithme) {
        // display message if necessary
        if ((plr->message && !message_nottobefuckedwith) ||
            (plr->message && message_dontfuckwithme)) {
            HUlib_addMessageToSText(&w_message, nullptr, DEH_String(plr->message));
            plr->message = nullptr;
            message_on = true;
            ++messageSerial;
            message_counter = HU_MSGTIMEOUT;
            message_nottobefuckedwith = message_dontfuckwithme;
            message_dontfuckwithme = false;
        }

    } // else message_on = false;

    // check for incoming chat characters
    if (G_Session().netgame) {
        for (i = 0; i < MAXPLAYERS; i++) {
            if (!G_Session().playeringame[i])
                continue;
            c = players[i].cmd.chatchar;
            if (i != G_Session().consoleplayer && c) {
                if (c <= HU_BROADCAST)
                    chat_dest[i] = c;
                else {
                    if (c >= 'a' && c <= 'z')
                        c = (char)shiftxform[(unsigned char)c];
                    rc = HUlib_keyInIText(&w_inputbuffer[i], c);
                    if (rc && c == KEY_ENTER) {
                        if (w_inputbuffer[i].l.len &&
                            (chat_dest[i] == G_Session().consoleplayer + 1 ||
                             chat_dest[i] == HU_BROADCAST)) {
                            // "NAME: " (theirs, once known), else "Green: ".
                            static std::string prefix;
                            PER_GAME(prefix);
                            const char* name = I_NetPlayerName(i);
                            prefix = name ? std::string(name) + ": " : player_names[i];
                            HUlib_addMessageToSText(&w_message, prefix.c_str(),
                                                    w_inputbuffer[i].l.l);
                            I_Printf("chat: %s%s\n", prefix.c_str(), w_inputbuffer[i].l.l);

                            message_nottobefuckedwith = true;
                            message_on = true;
                            ++messageSerial;
                            message_counter = HU_MSGTIMEOUT;
                            if (D_Game().gamemode == commercial)
                                S_StartSound(nullptr, sfx_radio);
                            else
                                S_StartSound(nullptr, sfx_tink);
                        }
                        HUlib_resetIText(&w_inputbuffer[i]);
                    }
                }
                players[i].cmd.chatchar = 0;
            }
        }
    }
}

constexpr auto QUEUESIZE = 128;

static char chatchars[QUEUESIZE];
static int head = 0;
static int tail = 0;


static void HU_queueChatChar(char c)
{
    if (((head + 1) & (QUEUESIZE - 1)) == tail) {
        plr->message = HUSTR_MSGU;
    } else {
        chatchars[head] = c;
        head = (head + 1) & (QUEUESIZE - 1);
    }
}

char HU_dequeueChatChar()
{
    char c;

    if (head != tail) {
        c = chatchars[tail];
        tail = (tail + 1) & (QUEUESIZE - 1);
    } else {
        c = 0;
    }

    return c;
}

boolean HU_Responder(event_t* ev)
{
    static char lastmessage[HU_MAXLINELENGTH + 1];
    PER_GAME(lastmessage);
    const char* macromessage;
    boolean eatkey = false;
    static boolean shiftdown = false;
    static boolean altdown = false;
    PER_GAME(shiftdown, altdown);
    unsigned char c;
    int i;
    int numplayers;

    static char destination_keys[MAXPLAYERS] = {HUSTR_KEYGREEN, HUSTR_KEYINDIGO, HUSTR_KEYBROWN,
                                                HUSTR_KEYRED};

    static int num_nobrainers = 0;
    PER_GAME(num_nobrainers);

    numplayers = 0;
    for (i = 0; i < MAXPLAYERS; i++)
        numplayers += G_Session().playeringame[i];

    if (ev->data1 == KEY_RSHIFT) {
        shiftdown = ev->type == ev_keydown;
        return false;
    } else if (ev->data1 == KEY_RALT || ev->data1 == KEY_LALT) {
        altdown = ev->type == ev_keydown;
        return false;
    }

    if (ev->type != ev_keydown)
        return false;

    if (g_quickChat) {
        const int key = ev->data1;
        const int count = static_cast<int>(quickChatList().size());
        if (count && (key == KEY_UPARROW || key == M_Settings().key_up))
            g_quickChatItem = (g_quickChatItem + count - 1) % count;
        else if (count && (key == KEY_DOWNARROW || key == M_Settings().key_down))
            g_quickChatItem = (g_quickChatItem + 1) % count;
        else if (key == KEY_QUICKCHAT || key == M_Settings().key_use ||
                 key == M_Settings().key_fire || key == KEY_ENTER) {
            HU_SendChatMacro(g_quickChatItem);
            g_quickChat = false;
        } else if (key == KEY_ESCAPE || key == KEY_TAB) {
            g_quickChat = false;
        }
        return key != KEY_ESCAPE; // (START still opens the menu)
    }
    if (ev->data1 == KEY_QUICKCHAT) {
        if (G_Session().netgame && !chat_on) {
            g_quickChat = true;
            g_quickChatItem = std::clamp(g_quickChatItem, 0,
                                         std::max(0, static_cast<int>(quickChatList().size()) - 1));
        }
        return true;
    }

    if (!chat_on) {
        if (ev->data1 == HU_MSGREFRESH) {
            message_on = true;
            ++messageSerial;
            message_counter = HU_MSGTIMEOUT;
            eatkey = true;
        } else if (G_Session().netgame && ev->data1 == HU_INPUTTOGGLE) {
            eatkey = chat_on = true;
            HUlib_resetIText(&w_chat);
            HU_queueChatChar(HU_BROADCAST);
        } else if (G_Session().netgame && numplayers > 2) {
            for (i = 0; i < MAXPLAYERS; i++) {
                if (ev->data1 == destination_keys[i]) {
                    if (G_Session().playeringame[i] && i != G_Session().consoleplayer) {
                        eatkey = chat_on = true;
                        HUlib_resetIText(&w_chat);
                        HU_queueChatChar(i + 1);
                        break;
                    } else if (i == G_Session().consoleplayer) {
                        num_nobrainers++;
                        if (num_nobrainers < 3)
                            plr->message = HUSTR_TALKTOSELF1;
                        else if (num_nobrainers < 6)
                            plr->message = HUSTR_TALKTOSELF2;
                        else if (num_nobrainers < 9)
                            plr->message = HUSTR_TALKTOSELF3;
                        else if (num_nobrainers < 32)
                            plr->message = HUSTR_TALKTOSELF4;
                        else
                            plr->message = HUSTR_TALKTOSELF5;
                    }
                }
            }
        }
    } else {
        c = ev->data1;
        // send a macro
        if (altdown) {
            c = c - '0';
            if (c > 9)
                return false;
            // I_Printf ("got here\n");
            macromessage = M_Settings().chat_macros[c];

            // kill last message with a '\n'
            HU_queueChatChar(KEY_ENTER); // DEBUG!!!

            // send the macro message
            while (*macromessage)
                HU_queueChatChar(*macromessage++);
            HU_queueChatChar(KEY_ENTER);

            // leave chat mode and notify that it was sent
            chat_on = false;
            std::snprintf(lastmessage, sizeof(lastmessage), "%s", M_Settings().chat_macros[c]);
            plr->message = lastmessage;
            eatkey = true;
        } else {
            if (D_Game().language == french)
                c = ForeignTranslation(c);
            if (shiftdown || (c >= 'a' && c <= 'z'))
                c = shiftxform[c];
            eatkey = HUlib_keyInIText(&w_chat, c);
            if (eatkey) {
                // static unsigned char buf[20]; // DEBUG
                HU_queueChatChar(c);

                // snprintf(buf, sizeof(buf), "KEY: %d => %d", ev->data1, c);
                //      plr->message = buf;
            }
            if (c == KEY_ENTER) {
                chat_on = false;
                if (w_chat.l.len) {
                    std::snprintf(lastmessage, sizeof(lastmessage), "%s", w_chat.l.l);
                    plr->message = lastmessage;
                }
            } else if (c == KEY_ESCAPE)
                chat_on = false;
        }
    }

    return eatkey;
}

//
// HU_DrawPerf
// Frame rate, top right, in the HUD font; with the debug options, the tics
// and where the frame time goes.
//
namespace {

void drawRightAligned(int y, const char* text)
{
    auto glyph = [](char c) -> patch_t* {
        const int i = std::toupper(static_cast<unsigned char>(c)) - HU_FONTSTART;
        return i >= 0 && i < HU_FONTSIZE ? hu_font[i] : nullptr;
    };
    constexpr int kSpace = 4;
    int width = 0;
    for (const char* p = text; *p; ++p)
        width += glyph(*p) && *p != ' ' ? SHORT(glyph(*p)->width) : kSpace;
    int x = V_ClassicRight() - width - 2;
    for (const char* p = text; *p; ++p) {
        patch_t* g = glyph(*p);
        if (!g || *p == ' ') {
            x += kSpace;
            continue;
        }
        V_DrawPatchDirect(x, y, 0, g);
        x += SHORT(g->width);
    }
}

} // namespace

void HU_DrawPerf(const PerfReport& r)
{
    const V_RowsAt top(V_Rows::Top); // (the frame's top right)
    const auto ms = [&](PerfSection s) { return r.msPerFrame[static_cast<int>(s)]; };
    char line[64];
    const int step = SHORT(hu_font[0]->height) + 1;
    int y = 2;
    if (!M_Settings().debug_options) {
        std::snprintf(line, sizeof(line), "%d FPS", r.framesPerSecond);
        drawRightAligned(y, line);
        return;
    }
    std::snprintf(line, sizeof(line), "%d FPS %d TICS", r.framesPerSecond, r.ticsPerSecond);
    drawRightAligned(y, line);
    y += step;
    std::snprintf(line, sizeof(line), "GAME %.1f VIEW %.1f 2D %.1f", r.msPerTic,
                  ms(PerfSection::View), ms(PerfSection::Draw2D));
    drawRightAligned(y, line);
    y += step;
    std::snprintf(line, sizeof(line), "SHOW %.1f GPU %.1f", ms(PerfSection::Present), r.gpuWaitMs);
    drawRightAligned(y, line);
    // (No sound line: it is always the Media Engine's, and doom.log's perf
    // lines say how busy.)
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_quickChat, g_quickChatItem, always_off, message_on, shiftxform, headsupactive,
         messageSerial, w_inputbuffer, message_counter, message_dontfuckwithme,
         message_nottobefuckedwith, plr, head, tail, w_chat, chat_on, hu_font, w_title, chat_dest,
         chatchars, w_message);

} // namespace engine
