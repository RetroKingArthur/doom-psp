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
// DESCRIPTION:
//	DOOM selection menu, options, episode etc.
//	Sliders and icons. Kinda widget stuff.
//
//-----------------------------------------------------------------------------

#include <cstdio>
#include <cstring>
#include <string>
#include <cstdlib>
#include <algorithm>
#include <cctype>


#include "game/d_deh.h"
#include "core/per_game.h"
#include "game/g_mapinfo.h"
#include "core/doomdef.h"
#include "game/g_demo.h"
#include "core/dstrings.h"

#include "game/d_main.h"
#include "game/d_session.h"

#include "sys/i_busy.h"
#include "sys/i_system.h"
#include "sys/i_video.h"
#include "core/z_zone.h"
#include "render/v_buttons.h"
#include "render/v_video.h"
#include "wad/w_wad.h"

#include "render/r_local.h"


#include "ui/hu_stuff.h"

#include "game/g_game.h"

#include "core/m_argv.h"
#include "core/m_swap.h"

#include "sound/s_sound.h"
#include "sys/i_sound.h"

#include "core/doomstat.h"

// Data.
#include "core/sounds.h"

#include "ui/m_menu.h"
#include "game/m_misc.h"
#include "sys/i_input.h"
#include "sys/i_net.h"

#include "platform/Platform.h"
#include "game/m_settings.h"
#include "game/d_options.h"
#include "game/g_session.h"
#include "game/d_net.h"
#include "ui/am_map.h"

namespace engine {


//
// defaulted values
//

// Show messages has default, 0 = off, 1 = on


// Blocky mode, has default, 0 = high, 1 = normal

// temp for screenblocks (0-9)
static int screenSize;

// -1 = no quicksave slot picked!
static int quickSaveSlot;

// 1 = message to be printed
static int messageToPrint;
// ...and here is the message string!
static const char* messageString;
static std::string messageText; // its storage, with the pad's buttons in it

// message x & y
static int messageLastMenuActive;

// timed message = no input from user
static boolean messageNeedsInput;

void (*messageRoutine)(int response);
using MessageRoutine = void (*)(int response);


static char gammamsg[5][26] = {GAMMALVL0, GAMMALVL1, GAMMALVL2, GAMMALVL3, GAMMALVL4};

// we are going to be entering a savegame string
static int saveStringEnter;
static int saveSlot;      // which slot to save in
static int saveCharIndex; // which char we're editing
// old save description before edit
static char saveOldString[SAVESTRINGSIZE];

static boolean inhelpscreens;
static boolean menuactive;

constexpr auto SKULLXOFF = -32;
constexpr auto LINEHEIGHT = 16;
// The scale of the text of the menu items this port added (and their
// values): the small font as tall as the pictures of id's (15 pixels).
constexpr int kBigText = 2;
// Where the values of a settings menu end (right-aligned).
constexpr int kValueRight = 312;

static char savegamestrings[10][SAVESTRINGSIZE];

static char endstring[160];


//
// MENU TYPEDEFS
//
struct menuitem_t
{
    // 0 = no cursor here, 1 = ok, 2 = arrows ok
    short status;

    // Graphic (patch lump) naming the item, or "" for none.
    const char* name;

    // choice = menu item #.
    // if status = 2,
    //   choice=0:leftarrow,1:rightarrow
    void (*routine)(int choice);

    // hotkey in menu
    char alphaKey;

    // Text label drawn with the HUD font, for items that have no graphic
    // in the IWAD (the PSP settings).
    const char* label = nullptr;
};


struct menu_t
{
    short numitems;          // # of menu items
    struct menu_t* prevMenu; // previous menu
    menuitem_t* menuitems;   // menu items
    void (*routine)();       // draw routine
    short x;
    short y;                       // x,y of menu
    short lastOn;                  // last item user was on in menu
    short lineHeight = LINEHEIGHT; // from one item to the next
};

static short itemOn;           // menu item skull is on
static short skullAnimCounter; // skull animation counter
static short whichSkull;       // which skull to draw

// graphic name of skulls
// warning: initializer-string for array of chars is too long
static char skullName[2][/*8*/ 9] = {"M_SKULL1", "M_SKULL2"};

// current menudef
static menu_t* currentMenu;

//
// PROTOTYPES
//
static void M_NewGame(int choice);
static void M_Episode(int choice);
static void M_ChooseSkill(int choice);
static void M_LoadGame(int choice);
static void M_SaveGame(int choice);
static void M_Options(int choice);
static void M_EndGame(int choice);
static void M_ReadThis(int choice);
static void M_ReadThis2(int choice);
static void M_QuitDOOM(int choice);

static void M_ChangeMessages(int choice);
static void M_PspSettings(int choice);
static void M_SfxVol(int choice);
static void M_MusicVol(int choice);
static void M_ChangeDetail(int choice);
static void M_SizeDisplay(int choice);
void M_StartGame(int choice);
static void M_Sound(int choice);

static void M_FinishReadThis(int choice);
static void M_LoadSelect(int choice);
static void M_SaveSelect(int choice);
static void M_ReadSaveStrings();
static void M_QuickSave();
static void M_QuickLoad();

static void M_DrawMainMenu();
static void M_DrawReadThis1();
static void M_DrawReadThis2();
static void M_DrawNewGame();
static void M_DrawEpisode();
static void M_DrawOptions();
static void M_DrawSound();
static void M_DrawLoad();
static void M_DrawSave();

static void M_DrawSaveLoadBorder(int x, int y);
static void M_SetupNextMenu(menu_t* menudef);
static void M_DrawThermo(int x, int y, int thermWidth, int thermDot);
static int M_StringHeight(const char* string);
static void M_StartMessage(const char* string, MessageRoutine routine, boolean input);
static void M_ClearMenus();

// A settings menu's title, centred near the top (big text: the menus this
// port added have no title picture).
static void M_WriteHeading(const char* text)
{
    M_WriteText((ORIGWIDTH - M_StringWidth(text, kBigText)) / 2, 18, text, kBigText);
}

// An item's value, right-aligned on its row (y: the row's text top).
static void M_WriteValue(int y, const char* text)
{
    M_WriteText(kValueRight - M_StringWidth(text, kBigText), y, text, kBigText);
}


//
// DOOM MENU
//
enum
{
    newgame = 0,
    options,
    loadgame,
    savegame,
    readthis,
    quitdoom,
    main_end
};

static menuitem_t MainMenu[] = {{1, "M_NGAME", M_NewGame, 'n'},
                                {1, "M_OPTION", M_Options, 'o'},
                                {1, "M_LOADG", M_LoadGame, 'l'},
                                {1, "M_SAVEG", M_SaveGame, 's'},
                                // Another hickup with Special edition.
                                {1, "M_RDTHIS", M_ReadThis, 'r'},
                                {1, "M_QUITG", M_QuitDOOM, 'q'}};

static menu_t MainDef = {main_end, nullptr, MainMenu, M_DrawMainMenu, 97, 64, 0};


//
// EPISODE SELECT
//
enum
{
    ep1,
    ep2,
    ep3,
    ep4,
    ep_end
};

// The original four, then room for UMAPINFO's (at most 10 of its own).
constexpr int kMaxEpisodes = ep_end + 10;
static menuitem_t EpisodeMenu[kMaxEpisodes] = {{1, "M_EPI1", M_Episode, 'k'},
                                               {1, "M_EPI2", M_Episode, 't'},
                                               {1, "M_EPI3", M_Episode, 'i'},
                                               {1, "M_EPI4", M_Episode, 't'}};
// Where each item's game starts: episode, and map (0: the launcher's first
// map, GameOptions::firstmap).
static int episodeStart[kMaxEpisodes][2] = {{1, 0}, {2, 0}, {3, 0}, {4, 0}};

static menu_t EpiDef = {
    ep_end,        // # of menu items
    &MainDef,      // previous menu
    EpisodeMenu,   // menuitem_t ->
    M_DrawEpisode, // drawing routine ->
    48,
    63, // x,y
    ep1 // lastOn
};

//
// NEW GAME
//
enum
{
    killthings,
    toorough,
    hurtme,
    violence,
    nightmare,
    newg_end
};

static menuitem_t NewGameMenu[] = {{1, "M_JKILL", M_ChooseSkill, 'i'},
                                   {1, "M_ROUGH", M_ChooseSkill, 'h'},
                                   {1, "M_HURT", M_ChooseSkill, 'h'},
                                   {1, "M_ULTRA", M_ChooseSkill, 'u'},
                                   {1, "M_NMARE", M_ChooseSkill, 'n'}};

static menu_t NewDef = {
    newg_end,      // # of menu items
    &EpiDef,       // previous menu
    NewGameMenu,   // menuitem_t ->
    M_DrawNewGame, // drawing routine ->
    48,
    63,    // x,y
    hurtme // lastOn
};


//
// OPTIONS MENU
//
enum
{
    endgame,
    messages,
    detail,
    scrnsize,
    option_empty1,
    pspsettings,
    option_empty2,
    soundvol,
    opt_end
};

static menuitem_t OptionsMenu[] = {{1, "M_ENDGAM", M_EndGame, 'e'},
                                   {1, "M_MESSG", M_ChangeMessages, 'm'},
                                   {1, "M_DETAIL", M_ChangeDetail, 'g'},
                                   {2, "M_SCRNSZ", M_SizeDisplay, 's'},
                                   {-1, "", nullptr},
                                   {1, "", M_PspSettings, 'c', "CONTROLS & DISPLAY"},
                                   {-1, "", nullptr},
                                   {1, "M_SVOL", M_Sound, 's'}};

static menu_t OptionsDef = {opt_end, &MainDef, OptionsMenu, M_DrawOptions, 60, 37, 0};

//
// Back to the launcher (QUIT GAME): the game is unloaded (game/d_session).
//
void M_ToLauncher()
{
    // The game melts away onto black while this ends (the launcher then
    // shows the loading wheel).
    I_BusyBegin(BusyLook::MeltAway);
    D_QuitNetGame(); // (the others see this player leave, not fall silent)
    I_ShutdownNetwork();
    M_SaveDefaults();
    D_ToLauncher();
}

//
// CONTROLS & DISPLAY (PSP settings)
//
// Settings that only exist on this port and used to be reachable only by
// editing default.cfg. Left/right (or confirm) changes the value.
//
enum
{
    psp_alwaysrun,
    psp_stick,
    psp_turnspeed,
    psp_movespeed,
    psp_aspect,
    psp_smooth,
    psp_renderer,
    psp_crosshair,
    psp_framerate,
    psp_fps,     // the debug options, last: hidden unless the launcher's
    psp_hw_test, // SETTINGS allow them
    psp_end
};

static void M_ToggleAlwaysRun(int choice)
{
    M_EditSettings().always_run = !M_EditSettings().always_run;
}

static void M_ChangeStick(int choice)
{
    // MOVE + TURN, MOVE + STRAFE, OFF, round.
    M_EditSettings().joy_stick_mode =
        (M_Settings().joy_stick_mode + (choice ? 1 : kStickChoices - 1)) % kStickChoices;
}

static void M_StepPercent(int& value, int choice)
{
    value += choice ? 10 : -10;
    if (value < 50)
        value = 50;
    if (value > 200)
        value = 200;
}

static void M_ChangeTurnSpeed(int choice)
{
    M_StepPercent(M_EditSettings().joy_turn_sensitivity, choice);
}
static void M_ChangeMoveSpeed(int choice)
{
    M_StepPercent(M_EditSettings().joy_move_sensitivity, choice);
}

static void M_ToggleAspect(int choice)
{
    // 4:3, WIDE (a wider frame), FULL (the classic frame stretched); the
    // setting's values are 1, 2 and 0.
    static const int order[] = {1, 2, 0};
    int at = 0;
    while (at < 2 && order[at] != M_Settings().video_keep_aspect)
        ++at;
    at = (at + (choice == 0 ? 2 : 1)) % 3;
    M_EditSettings().video_keep_aspect = order[at];
    I_ApplyVideoOptions();
}

static void M_ToggleSmooth(int choice)
{
    M_EditSettings().video_smooth = !M_EditSettings().video_smooth;
    I_ApplyVideoOptions();
}

static void M_ChangeCrosshair(int choice)
{
    // OFF, then its colours, round.
    M_EditSettings().video_crosshair =
        (M_Settings().video_crosshair + (choice ? 1 : kCrosshairChoices - 1)) % kCrosshairChoices;
}

static void M_ToggleFrameRate(int choice)
{
    M_EditSettings().video_interpolate = !M_Settings().video_interpolate;
    I_ApplyVideoOptions(); // (paced by the display at 60)
}

static void M_ToggleRenderer(int choice)
{
    M_EditSettings().video_hardware = !M_EditSettings().video_hardware;
}

static void M_ChangeHwTest(int choice)
{
    // Off, fine floors, plain floors, no occlusion, no draw, no sky mask,
    // GE after, profile.
    M_EditSettings().video_hw_test = (M_EditSettings().video_hw_test + (choice ? 1 : 7)) % 8;
}

static void M_ToggleFps(int choice)
{
    M_EditSettings().video_show_fps = !M_EditSettings().video_show_fps;
}

static void M_DrawPspSettings();

static menuitem_t PspMenu[] = {
    {2, "", M_ToggleAlwaysRun, 'r', "ALWAYS RUN"}, {2, "", M_ChangeStick, 'k', "STICK"},
    {2, "", M_ChangeTurnSpeed, 't', "TURN SPEED"}, {2, "", M_ChangeMoveSpeed, 'm', "MOVE SPEED"},
    {2, "", M_ToggleAspect, 'a', "SCREEN"},        {2, "", M_ToggleSmooth, 's', "SMOOTHING"},
    {2, "", M_ToggleRenderer, 'h', "RENDERER"},    {2, "", M_ChangeCrosshair, 'c', "CROSSHAIR"},
    {2, "", M_ToggleFrameRate, 'p', "FRAME RATE"}, {2, "", M_ToggleFps, 'f', "FPS COUNTER"},
    {2, "", M_ChangeHwTest, 'x', "HW TEST"},
};

// (From y 36: its nine rows fit above the screen's foot; M_PspSettings
// moves them for the debug options' two more.)
static menu_t PspDef = {psp_end, &OptionsDef, PspMenu, M_DrawPspSettings, 36, 36, 0};

static void M_DrawPspSettings()
{
    M_WriteHeading("CONTROLS & DISPLAY");

    char value[16];
    auto row = [](int item) { return PspDef.y + PspDef.lineHeight * item + 1; };

    M_WriteValue(row(psp_alwaysrun), M_Settings().always_run ? "ON" : "OFF");
    M_WriteValue(row(psp_stick), M_StickShortName(M_Settings().joy_stick_mode));
    snprintf(value, sizeof(value), "%d%%", M_Settings().joy_turn_sensitivity);
    M_WriteValue(row(psp_turnspeed), value);
    snprintf(value, sizeof(value), "%d%%", M_Settings().joy_move_sensitivity);
    M_WriteValue(row(psp_movespeed), value);
    static const char* const screenModes[] = {"FULL", "4:3", "WIDE"};
    M_WriteValue(row(psp_aspect), screenModes[std::clamp(M_Settings().video_keep_aspect, 0, 2)]);
    M_WriteValue(row(psp_smooth), M_Settings().video_smooth ? "ON" : "OFF");
    // (Without the graphics hardware's renderer, as in the host build, it
    // stays at SOFTWARE.)
    M_WriteValue(row(psp_renderer),
                 platform::renderer3d() && M_Settings().video_hardware ? "HARDWARE" : "SOFTWARE");
    M_WriteValue(row(psp_crosshair), M_CrosshairName(M_Settings().video_crosshair));
    M_WriteValue(row(psp_framerate), M_Settings().video_interpolate ? "60 FPS" : "35 FPS");
    if (!M_Settings().debug_options)
        return;
    M_WriteValue(row(psp_fps), M_Settings().video_show_fps ? "ON" : "OFF");
    static const char* const kHwTests[] = {"OFF",     "FINE FLOORS", "PLAIN FLOORS", "NO OCCLUSION",
                                           "NO DRAW", "NO SKY MASK", "GE AFTER",     "PROFILE"};
    M_WriteValue(row(psp_hw_test), kHwTests[std::clamp(M_Settings().video_hw_test, 0, 7)]);
}

static void M_PspSettings(int choice)
{
    // The debug options are the last items: without them, the menu ends
    // before.
    PspDef.numitems = static_cast<short>(M_Settings().debug_options ? psp_end : psp_fps);
    // (Their eleven rows a little closer together, from higher up: above
    // the screen's foot still.)
    PspDef.y = static_cast<short>(M_Settings().debug_options ? 34 : 36);
    PspDef.lineHeight = static_cast<short>(M_Settings().debug_options ? 15 : LINEHEIGHT);
    PspDef.lastOn = std::min<short>(PspDef.lastOn, static_cast<short>(PspDef.numitems - 1));
    M_SetupNextMenu(&PspDef);
}

//
// Read This! MENU 1 & 2
//
enum
{
    rdthsempty1,
    read1_end
};

static menuitem_t ReadMenu1[] = {{1, "", M_ReadThis2, 0}};

static menu_t ReadDef1 = {read1_end, &MainDef, ReadMenu1, M_DrawReadThis1, 280, 185, 0};

enum
{
    rdthsempty2,
    read2_end
};

static menuitem_t ReadMenu2[] = {{1, "", M_FinishReadThis, 0}};

static menu_t ReadDef2 = {read2_end, &ReadDef1, ReadMenu2, M_DrawReadThis2, 330, 175, 0};

//
// SOUND VOLUME MENU
//
enum
{
    sfx_vol,
    sfx_empty1,
    music_vol,
    sfx_empty2,
    sound_end
};

static menuitem_t SoundMenu[] = {{2, "M_SFXVOL", M_SfxVol, 's'},
                                 {-1, "", nullptr},
                                 {2, "M_MUSVOL", M_MusicVol, 'm'},
                                 {-1, "", nullptr}};

static menu_t SoundDef = {sound_end, &OptionsDef, SoundMenu, M_DrawSound, 80, 64, 0};

//
// LOAD GAME MENU
//
enum
{
    load1,
    load2,
    load3,
    load4,
    load5,
    load6,
    load_end
};
static_assert(load_end == SAVESLOTS, "menu slots must match the save slots");

static menuitem_t LoadMenu[] = {{1, "", M_LoadSelect, '1'}, {1, "", M_LoadSelect, '2'},
                                {1, "", M_LoadSelect, '3'}, {1, "", M_LoadSelect, '4'},
                                {1, "", M_LoadSelect, '5'}, {1, "", M_LoadSelect, '6'}};

static menu_t LoadDef = {load_end, &MainDef, LoadMenu, M_DrawLoad, 80, 54, 0};

//
// SAVE GAME MENU
//
static menuitem_t SaveMenu[] = {{1, "", M_SaveSelect, '1'}, {1, "", M_SaveSelect, '2'},
                                {1, "", M_SaveSelect, '3'}, {1, "", M_SaveSelect, '4'},
                                {1, "", M_SaveSelect, '5'}, {1, "", M_SaveSelect, '6'}};

static menu_t SaveDef = {load_end, &MainDef, SaveMenu, M_DrawSave, 80, 54, 0};


//
// M_ReadSaveStrings
//  read the strings from the savegame files
//
static void M_ReadSaveStrings()
{
    for (int i = 0; i < load_end; i++) {
        if (!G_SaveSlotDescription(i, savegamestrings[i])) {
            std::snprintf(savegamestrings[i], sizeof(savegamestrings[i]), "%s", EMPTYSTRING);
            LoadMenu[i].status = 0;
            continue;
        }
        LoadMenu[i].status = 1;
    }
}


//
// M_LoadGame & Cie.
//
static void M_DrawLoad()
{
    int i;

    V_DrawPatchDirect(72, 28, 0, W_CacheLumpNameAs<patch_t>("M_LOADG", PU_CACHE));
    for (i = 0; i < load_end; i++) {
        M_DrawSaveLoadBorder(LoadDef.x, LoadDef.y + LINEHEIGHT * i);
        M_WriteText(LoadDef.x, LoadDef.y + LINEHEIGHT * i, savegamestrings[i]);
    }
}


//
// Draw border for the savegame description
//
static void M_DrawSaveLoadBorder(int x, int y)
{
    int i;

    V_DrawPatchDirect(x - 8, y + 7, 0, W_CacheLumpNameAs<patch_t>("M_LSLEFT", PU_CACHE));

    for (i = 0; i < 24; i++) {
        V_DrawPatchDirect(x, y + 7, 0, W_CacheLumpNameAs<patch_t>("M_LSCNTR", PU_CACHE));
        x += 8;
    }

    V_DrawPatchDirect(x, y + 7, 0, W_CacheLumpNameAs<patch_t>("M_LSRGHT", PU_CACHE));
}


//
// User wants to load this game
//
static void M_LoadSelect(int choice)
{
    G_LoadGame(choice);
    M_ClearMenus();
}

// Loading in a network game: not done here (every console must load the
// same at the same moment), but a save can be played on together: the
// host continues it from the launcher, and it is sent to the players.
static const char* const kLoadNetHow = "you can't load during a net game.\n\n"
                                       "to play on from a save together,\n"
                                       "host it from the launcher: in the\n"
                                       "game's details, square: host, and\n"
                                       "choose the save at start.\n\n" PRESSKEY;

//
// Selected from DOOM menu
//
static void M_LoadGame(int choice)
{
    if (G_Session().netgame) {
        M_StartMessage(kLoadNetHow, nullptr, false);
        return;
    }

    M_SetupNextMenu(&LoadDef);
    M_ReadSaveStrings();
}


//
//  M_SaveGame & Cie.
//
static void M_DrawSave()
{
    int i;

    V_DrawPatchDirect(72, 28, 0, W_CacheLumpNameAs<patch_t>("M_SAVEG", PU_CACHE));
    for (i = 0; i < load_end; i++) {
        M_DrawSaveLoadBorder(LoadDef.x, LoadDef.y + LINEHEIGHT * i);
        M_WriteText(LoadDef.x, LoadDef.y + LINEHEIGHT * i, savegamestrings[i]);
    }

    if (saveStringEnter) {
        i = M_StringWidth(savegamestrings[saveSlot]);
        M_WriteText(LoadDef.x + i, LoadDef.y + LINEHEIGHT * saveSlot, "_");
    }
}

//
// M_Responder calls this when user is finished
//
static void M_DoSave(int slot)
{
    G_SaveGame(slot, savegamestrings[slot]);
    M_ClearMenus();

    // PICK QUICKSAVE SLOT YET?
    if (quickSaveSlot == -2)
        quickSaveSlot = slot;
}

//
// User wants to save. Start string input for M_Responder
//
static void M_SaveSelect(int choice)
{
    saveSlot = choice;
    std::snprintf(saveOldString, sizeof(saveOldString), "%s", savegamestrings[choice]);

    // Suggest the level name for empty slots.
    char name[SAVESTRINGSIZE];
    if (!strcmp(savegamestrings[choice], EMPTYSTRING)) {
        if (D_Game().gamemode == commercial)
            snprintf(name, sizeof(name), "MAP%02d", G_Session().gamemap);
        else
            snprintf(name, sizeof(name), "E%dM%d", G_Session().gameepisode, G_Session().gamemap);
    } else
        std::snprintf(name, sizeof(name), "%s", savegamestrings[choice]);

    // Name the save with the system's on-screen keyboard instead of
    // typing into the menu.
    if (I_EditText("Saved game name", name, SAVESTRINGSIZE - 1) && name[0]) {
        std::snprintf(savegamestrings[choice], sizeof(savegamestrings[choice]), "%s", name);
        M_DoSave(choice);
    } else
        std::snprintf(savegamestrings[choice], sizeof(savegamestrings[choice]), "%s",
                      saveOldString);
}

//
// Selected from DOOM menu
//
static void M_SaveGame(int choice)
{
    if (!G_Session().usergame) {
        M_StartMessage(SAVEDEAD, nullptr, false);
        return;
    }

    if (G_Session().gamestate != GS_LEVEL)
        return;

    M_SetupNextMenu(&SaveDef);
    M_ReadSaveStrings();
}


//
//      M_QuickSave
//
static char tempstring[80];

static void M_QuickSaveResponse(int ch)
{
    if (ch == 'y') {
        M_DoSave(quickSaveSlot);
        S_StartSound(nullptr, sfx_swtchx);
    }
}

static void M_QuickSave()
{
    if (!G_Session().usergame) {
        S_StartSound(nullptr, sfx_oof);
        return;
    }

    if (G_Session().gamestate != GS_LEVEL)
        return;

    if (quickSaveSlot < 0) {
        M_StartControlPanel();
        M_ReadSaveStrings();
        M_SetupNextMenu(&SaveDef);
        quickSaveSlot = -2; // means to pick a slot now
        return;
    }
    snprintf(tempstring, sizeof(tempstring), QSPROMPT, savegamestrings[quickSaveSlot]);
    M_StartMessage(tempstring, M_QuickSaveResponse, true);
}


//
// M_QuickLoad
//
static void M_QuickLoadResponse(int ch)
{
    if (ch == 'y') {
        M_LoadSelect(quickSaveSlot);
        S_StartSound(nullptr, sfx_swtchx);
    }
}


static void M_QuickLoad()
{
    if (G_Session().netgame) {
        M_StartMessage(kLoadNetHow, nullptr, false);
        return;
    }

    if (quickSaveSlot < 0) {
        M_StartMessage(QSAVESPOT, nullptr, false);
        return;
    }
    snprintf(tempstring, sizeof(tempstring), QLPROMPT, savegamestrings[quickSaveSlot]);
    M_StartMessage(tempstring, M_QuickLoadResponse, true);
}


//
// Read This Menus
// Had a "quick hack to fix romero bug"
//
static void M_DrawReadThis1()
{
    inhelpscreens = true;
    switch (D_Game().gamemode) {
    case commercial:
        V_DrawPatchDirect(0, 0, 0, W_CacheLumpNameAs<patch_t>("HELP", PU_CACHE));
        break;
    case shareware:
    case registered:
    case retail:
        V_DrawPatchDirect(0, 0, 0, W_CacheLumpNameAs<patch_t>("HELP1", PU_CACHE));
        break;
    default:
        break;
    }
}


//
// Read This Menus - optional second page.
//
static void M_DrawReadThis2()
{
    inhelpscreens = true;
    switch (D_Game().gamemode) {
    case retail:
    case commercial:
        // This hack keeps us from having to change menus.
        V_DrawPatchDirect(0, 0, 0, W_CacheLumpNameAs<patch_t>("CREDIT", PU_CACHE));
        break;
    case shareware:
    case registered:
        V_DrawPatchDirect(0, 0, 0, W_CacheLumpNameAs<patch_t>("HELP2", PU_CACHE));
        break;
    default:
        break;
    }
}


//
// Change Sfx & Music volumes
//
static void M_DrawSound()
{
    V_DrawPatchDirect(60, 38, 0, W_CacheLumpNameAs<patch_t>("M_SVOL", PU_CACHE));

    M_DrawThermo(SoundDef.x, SoundDef.y + LINEHEIGHT * (sfx_vol + 1), 16,
                 M_Settings().snd_SfxVolume);

    M_DrawThermo(SoundDef.x, SoundDef.y + LINEHEIGHT * (music_vol + 1), 16,
                 M_Settings().snd_MusicVolume);
}

static void M_Sound(int choice)
{
    M_SetupNextMenu(&SoundDef);
}

static void M_SfxVol(int choice)
{
    switch (choice) {
    case 0:
        if (M_Settings().snd_SfxVolume)
            M_EditSettings().snd_SfxVolume--;
        break;
    case 1:
        if (M_Settings().snd_SfxVolume < 15)
            M_EditSettings().snd_SfxVolume++;
        break;
    }

    S_SetSfxVolume(M_Settings().snd_SfxVolume /* *8 */);
}

static void M_MusicVol(int choice)
{
    switch (choice) {
    case 0:
        if (M_Settings().snd_MusicVolume)
            M_EditSettings().snd_MusicVolume--;
        break;
    case 1:
        if (M_Settings().snd_MusicVolume < 15)
            M_EditSettings().snd_MusicVolume++;
        break;
    }

    S_SetMusicVolume(M_Settings().snd_MusicVolume /* *8 */);
}


//
// M_DrawMainMenu
//
static void M_DrawMainMenu()
{
    V_DrawPatchDirect(94, 2, 0, W_CacheLumpNameAs<patch_t>("M_DOOM", PU_CACHE));
}


//
// M_NewGame
//
static void M_DrawNewGame()
{
    V_DrawPatchDirect(96, 14, 0, W_CacheLumpNameAs<patch_t>("M_NEWG", PU_CACHE));
    V_DrawPatchDirect(54, 38, 0, W_CacheLumpNameAs<patch_t>("M_SKILL", PU_CACHE));
}

//
//      M_Episode
//
static int epi;

// The selected episode's first map.
static int M_EpisodeMap()
{
    const int map = episodeStart[epi][1];
    return map ? map : D_Options().firstmap;
}

static void M_NewGame(int choice)
{
    if (G_Session().netgame && !G_DemoPlayback()) {
        M_StartMessage(NEWGAME, nullptr, false);
        return;
    }

    // One episode (Doom II, or a UMAPINFO list of one): straight to skill.
    if (EpiDef.numitems <= 1 || (D_Game().gamemode == commercial && EpiDef.numitems < 2)) {
        epi = 0;
        NewDef.prevMenu = &MainDef;
        M_SetupNextMenu(&NewDef);
    } else {
        NewDef.prevMenu = &EpiDef;
        M_SetupNextMenu(&EpiDef);
    }
}


static void M_DrawEpisode()
{
    V_DrawPatchDirect(54, 38, 0, W_CacheLumpNameAs<patch_t>("M_EPISOD", PU_CACHE));
}

static void M_VerifyNightmare(int ch)
{
    if (ch != 'y')
        return;

    G_DeferedInitNew(sk_nightmare, episodeStart[epi][0], M_EpisodeMap());
    M_ClearMenus();
}

static void M_ChooseSkill(int choice)
{
    if (choice == nightmare) {
        M_StartMessage(NIGHTMARE, M_VerifyNightmare, true);
        return;
    }

    G_DeferedInitNew(static_cast<skill_t>(choice), episodeStart[epi][0], M_EpisodeMap());
    M_ClearMenus();
}

static void M_Episode(int choice)
{
    if ((D_Game().gamemode == shareware) && choice && !G_HaveUmapinfo()) {
        M_StartMessage(SWSTRING, nullptr, false);
        M_SetupNextMenu(&ReadDef1);
        return;
    }

    // Yet another hack...
    if ((D_Game().gamemode == registered) && (choice > 2)) {
        I_Printf("M_Episode: 4th episode requires UltimateDOOM\n");
    }

    epi = choice;
    M_SetupNextMenu(&NewDef);
}


//
// M_Options
//
static char detailNames[2][9] = {"M_GDHIGH", "M_GDLOW"};
static char msgNames[2][9] = {"M_MSGOFF", "M_MSGON"};


static void M_DrawOptions()
{
    V_DrawPatchDirect(108, 15, 0, W_CacheLumpNameAs<patch_t>("M_OPTTTL", PU_CACHE));

    V_DrawPatchDirect(OptionsDef.x + 175, OptionsDef.y + LINEHEIGHT * detail, 0,
                      W_CacheLumpNameAs<patch_t>(detailNames[M_Settings().detailLevel], PU_CACHE));

    V_DrawPatchDirect(OptionsDef.x + 120, OptionsDef.y + LINEHEIGHT * messages, 0,
                      W_CacheLumpNameAs<patch_t>(msgNames[M_Settings().showMessages], PU_CACHE));

    M_DrawThermo(OptionsDef.x, OptionsDef.y + LINEHEIGHT * (scrnsize + 1), 9, screenSize);
}

static void M_Options(int choice)
{
    M_SetupNextMenu(&OptionsDef);
}


//
//      Toggle messages on/off
//
static void M_ChangeMessages(int choice)
{
    M_EditSettings().showMessages = 1 - M_EditSettings().showMessages;

    if (!M_Settings().showMessages)
        players[G_Session().consoleplayer].message = MSGOFF;
    else
        players[G_Session().consoleplayer].message = MSGON;

    HU_ShowNextMessage(); // even with messages off
}


//
// M_EndGame
//
static void M_EndGameResponse(int ch)
{
    if (ch != 'y')
        return;

    currentMenu->lastOn = itemOn;
    M_ClearMenus();
    D_StartTitle();
}

static void M_EndGame(int choice)
{
    if (!G_Session().usergame) {
        S_StartSound(nullptr, sfx_oof);
        return;
    }

    if (G_Session().netgame) {
        M_StartMessage(NETEND, nullptr, false);
        return;
    }

    M_StartMessage(ENDGAME, M_EndGameResponse, true);
}


//
// M_ReadThis
//
static void M_ReadThis(int choice)
{
    M_SetupNextMenu(&ReadDef1);
}

static void M_ReadThis2(int choice)
{
    M_SetupNextMenu(&ReadDef2);
}

static void M_FinishReadThis(int choice)
{
    M_SetupNextMenu(&MainDef);
}


//
// M_QuitDOOM
//
static int quitsounds[8] = {sfx_pldeth, sfx_dmpain, sfx_popain, sfx_slop,
                            sfx_telept, sfx_posit1, sfx_posit3, sfx_sgtatk};

static int quitsounds2[8] = {sfx_vilact, sfx_getpow, sfx_boscub, sfx_slop,
                             sfx_skeswg, sfx_kntdth, sfx_bspact, sfx_sgtatk};


// Quitting, as PSP games do, leaves the game for the launcher, not the
// system (its HOME button does that); a game started directly (-iwad in
// doomargs.txt, which a restart would start again) quits.
static void M_QuitResponse(int ch)
{
    if (ch != 'y')
        return;
    if (!G_Session().netgame) {
        if (D_Game().gamemode == commercial)
            S_StartSound(nullptr, quitsounds2[(G_Session().gametic >> 2) & 7]);
        else
            S_StartSound(nullptr, quitsounds[(G_Session().gametic >> 2) & 7]);
        I_WaitVBL(105);
    }
    if (M_CheckParm("-iwad"))
        I_Quit();
    M_ToLauncher();
}


static void M_QuitDOOM(int choice)
{
    // We pick index 0 which is language sensitive,
    //  or one at random, between 1 and maximum number.
    const char* const* messages = D_Game().gamemode == commercial ? doom2_endmsg : doom1_endmsg;
    const int index =
        D_Game().language != english ? 0 : (G_Session().gametic % (NUM_QUITMESSAGES - 1)) + 1;
    snprintf(endstring, sizeof(endstring), "%s\n\n" DOSY, DEH_String(messages[index]));

    M_StartMessage(endstring, M_QuitResponse, true);
}


static void M_ChangeDetail(int choice)
{
    M_EditSettings().detailLevel = 1 - M_EditSettings().detailLevel;

    // FIXME - does not work. Remove anyway?
    I_Printf("M_ChangeDetail: low detail mode n.a.\n");


    /*R_SetViewSize (screenblocks, detailLevel);

    if (!detailLevel)
	players[consoleplayer].message = DETAILHI;
    else
	players[consoleplayer].message = DETAILLO;*/
}


static void M_SizeDisplay(int choice)
{
    switch (choice) {
    case 0:
        if (screenSize > 0) {
            M_EditSettings().screenblocks--;
            screenSize--;
        }
        break;
    case 1:
        if (screenSize < 8) {
            M_EditSettings().screenblocks++;
            screenSize++;
        }
        break;
    }


    R_SetViewSize(M_Settings().screenblocks, M_Settings().detailLevel);
}


//
//      Menu Functions
//
static void M_DrawThermo(int x, int y, int thermWidth, int thermDot)
{
    int xx;
    int i;

    xx = x;
    V_DrawPatchDirect(xx, y, 0, W_CacheLumpNameAs<patch_t>("M_THERML", PU_CACHE));
    xx += 8;
    for (i = 0; i < thermWidth; i++) {
        V_DrawPatchDirect(xx, y, 0, W_CacheLumpNameAs<patch_t>("M_THERMM", PU_CACHE));
        xx += 8;
    }
    V_DrawPatchDirect(xx, y, 0, W_CacheLumpNameAs<patch_t>("M_THERMR", PU_CACHE));

    V_DrawPatchDirect((x + 8) + thermDot * 8, y, 0,
                      W_CacheLumpNameAs<patch_t>("M_THERMO", PU_CACHE));
}

// A yes/no prompt names the keys y and n ("press y or n.", "(press y to
// quit)"); on the pad they are the confirm and back buttons, so the prompt
// shows those instead, as the system assigns them (X or O confirms).
static std::string M_PadPrompt(std::string text)
{
    const char yes = V_ButtonChar(V_ConfirmButton());
    const char no = V_ButtonChar(V_BackButton());
    auto isLetter = [&](std::size_t i) {
        return i < text.size() && std::isalpha(static_cast<unsigned char>(text[i]));
    };
    // "press y", case aside, a whole word; then " or n".
    auto matches = [&](std::size_t at, const char* word) {
        const std::size_t n = std::strlen(word);
        if (at + n > text.size())
            return false;
        for (std::size_t i = 0; i < n; ++i)
            if (std::tolower(static_cast<unsigned char>(text[at + i])) != word[i])
                return false;
        return !isLetter(at + n);
    };
    // Only on the prompt's last line: the message above is the game's own
    // (Freedoom's "I wouldn't press Y if I were you" stays as it is).
    const std::size_t lastLine = text.rfind('\n');
    for (std::size_t at = lastLine == std::string::npos ? 0 : lastLine + 1; at < text.size();
         ++at) {
        if (at > 0 && isLetter(at - 1))
            continue;
        if (!matches(at, "press y"))
            continue;
        at += 6;
        text[at] = yes;
        if (matches(at + 1, " or n"))
            text[at + 5] = no;
    }
    return text;
}

static void M_StartMessage(const char* string, MessageRoutine routine, boolean input)
{
    messageLastMenuActive = menuactive;
    messageToPrint = 1;
    messageText = DEH_String(string);
    if (input)
        messageText = M_PadPrompt(messageText);
    messageString = messageText.c_str();
    messageRoutine = routine;
    messageNeedsInput = input;
    menuactive = true;
}

//
// Find string width from hu_font chars
//
int M_StringWidth(const char* string, int scale)
{
    int i;
    int w = 0;
    int c;

    for (i = 0; i < strlen(string); i++) {
        if (V_IsButtonChar(string[i])) {
            w += V_ButtonAdvance(string[i]);
            continue;
        }
        c = toupper(string[i]) - HU_FONTSTART;
        if (c < 0 || c >= HU_FONTSIZE)
            w += 4 * scale;
        else
            w += SHORT(HU_FontChar(c)->width) * scale;
    }

    return w;
}


//
//      Find string height from hu_font chars
//
static int M_StringHeight(const char* string)
{
    int i;
    int h;
    int height = SHORT(HU_FontChar(0)->height);

    h = height;
    for (i = 0; i < strlen(string); i++)
        if (string[i] == '\n')
            h += height;

    return h;
}


//
//      Write a string using the hu_font
//      (scale 2: as tall as the menus' pictures, for the items this port
//      added, which have none)
//
void M_WriteText(int x, int y, const char* string, int scale)
{
    int w;
    const char* ch;
    int c;
    int cx;
    int cy;


    ch = string;
    cx = x;
    cy = y;

    while (true) {
        c = *ch++;
        if (!c)
            break;
        if (c == '\n') {
            cx = x;
            cy += 12;
            continue;
        }
        if (V_IsButtonChar(static_cast<char>(c))) {
            // (In the classic screen's coordinates, as patches.)
            V_DrawButton(cx + WIDESCREENDELTA, cy, static_cast<char>(c),
                         W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE));
            cx += V_ButtonAdvance(static_cast<char>(c));
            continue;
        }

        c = toupper(c) - HU_FONTSTART;
        if (c < 0 || c >= HU_FONTSIZE) {
            cx += 4 * scale;
            continue;
        }

        w = SHORT(HU_FontChar(c)->width) * scale;
        if (cx + w > ORIGWIDTH + WIDESCREENDELTA)
            break;
        if (scale == 1)
            V_DrawPatchDirect(cx, cy, 0, HU_FontChar(c));
        else
            V_DrawPatchScaled(cx, cy, 0, HU_FontChar(c), scale);
        cx += w;
    }
}


//
// CONTROL PANEL
//

//
// M_Responder
//
boolean M_Responder(event_t* ev)
{
    int ch;
    int i;
    static int joywait = 0;
    static int mousewait = 0;
    static int mousey = 0;
    static int lasty = 0;
    static int mousex = 0;
    static int lastx = 0;
    PER_GAME(joywait, mousewait, mousey, lasty, mousex, lastx);

    ch = -1;

    if (ev->type == ev_joystick && joywait < I_GetTime()) {
        if (ev->data3 == -1) {
            ch = KEY_UPARROW;
            joywait = I_GetTime() + 5;
        } else if (ev->data3 == 1) {
            ch = KEY_DOWNARROW;
            joywait = I_GetTime() + 5;
        }

        if (ev->data2 == -1) {
            ch = KEY_LEFTARROW;
            joywait = I_GetTime() + 2;
        } else if (ev->data2 == 1) {
            ch = KEY_RIGHTARROW;
            joywait = I_GetTime() + 2;
        }

        if (ev->data1 & 1) {
            ch = KEY_ENTER;
            joywait = I_GetTime() + 5;
        }
        if (ev->data1 & 2) {
            ch = KEY_BACKSPACE;
            joywait = I_GetTime() + 5;
        }
    } else {
        if (ev->type == ev_mouse && mousewait < I_GetTime()) {
            mousey += ev->data3;
            if (mousey < lasty - 30) {
                ch = KEY_DOWNARROW;
                mousewait = I_GetTime() + 5;
                mousey = lasty -= 30;
            } else if (mousey > lasty + 30) {
                ch = KEY_UPARROW;
                mousewait = I_GetTime() + 5;
                mousey = lasty += 30;
            }

            mousex += ev->data2;
            if (mousex < lastx - 30) {
                ch = KEY_LEFTARROW;
                mousewait = I_GetTime() + 5;
                mousex = lastx -= 30;
            } else if (mousex > lastx + 30) {
                ch = KEY_RIGHTARROW;
                mousewait = I_GetTime() + 5;
                mousex = lastx += 30;
            }

            if (ev->data1 & 1) {
                ch = KEY_ENTER;
                mousewait = I_GetTime() + 15;
            }

            if (ev->data1 & 2) {
                ch = KEY_BACKSPACE;
                mousewait = I_GetTime() + 15;
            }
        } else if (ev->type == ev_keydown) {
            ch = ev->data1;
        }
    }

    if (ch == -1)
        return false;


    // Save Game string input
    if (saveStringEnter) {
        switch (ch) {
        case KEY_BACKSPACE:
            if (saveCharIndex > 0) {
                saveCharIndex--;
                savegamestrings[saveSlot][saveCharIndex] = 0;
            }
            break;

        case KEY_ESCAPE:
            saveStringEnter = 0;
            std::snprintf(savegamestrings[saveSlot], sizeof(savegamestrings[saveSlot]), "%s",
                          saveOldString);
            break;

        case KEY_ENTER:
            saveStringEnter = 0;
            if (savegamestrings[saveSlot][0])
                M_DoSave(saveSlot);
            break;

        default:
            ch = toupper(ch);
            if (ch != 32)
                if (ch - HU_FONTSTART < 0 || ch - HU_FONTSTART >= HU_FONTSIZE)
                    break;
            if (ch >= 32 && ch <= 127 && saveCharIndex < SAVESTRINGSIZE - 1 &&
                M_StringWidth(savegamestrings[saveSlot]) < (SAVESTRINGSIZE - 2) * 8) {
                savegamestrings[saveSlot][saveCharIndex++] = ch;
                savegamestrings[saveSlot][saveCharIndex] = 0;
            }
            break;
        }
        return true;
    }

    // Take care of any messages that need input
    if (messageToPrint) {
        // Pad confirm/cancel answer yes/no prompts.
        if (messageNeedsInput == true) {
            if (ch == KEY_ENTER)
                ch = 'y';
            else if (ch == KEY_BACKSPACE)
                ch = 'n';
        }
        if (messageNeedsInput == true && !(ch == ' ' || ch == 'n' || ch == 'y' || ch == KEY_ESCAPE))
            return false;

        menuactive = messageLastMenuActive;
        messageToPrint = 0;
        if (messageRoutine)
            messageRoutine(ch);

        menuactive = false;
        S_StartSound(nullptr, sfx_swtchx);
        return true;
    }

    if (D_Options().devparm && ch == KEY_F1) {
        G_ScreenShot();
        return true;
    }


    // F-Keys
    if (!menuactive)
        switch (ch) {
        case KEY_MINUS: // Screen size down
            if (AM_Active() || HU_ChatOn())
                return false;
            M_SizeDisplay(0);
            S_StartSound(nullptr, sfx_stnmov);
            return true;

        case KEY_EQUALS: // Screen size up
            if (AM_Active() || HU_ChatOn())
                return false;
            M_SizeDisplay(1);
            S_StartSound(nullptr, sfx_stnmov);
            return true;

        case KEY_F1: // Help key
            M_StartControlPanel();

            if (D_Game().gamemode == retail)
                currentMenu = &ReadDef2;
            else
                currentMenu = &ReadDef1;

            itemOn = 0;
            S_StartSound(nullptr, sfx_swtchn);
            return true;

        case KEY_F2: // Save
            M_StartControlPanel();
            S_StartSound(nullptr, sfx_swtchn);
            M_SaveGame(0);
            return true;

        case KEY_F3: // Load
            M_StartControlPanel();
            S_StartSound(nullptr, sfx_swtchn);
            M_LoadGame(0);
            return true;

        case KEY_F4: // Sound Volume
            M_StartControlPanel();
            currentMenu = &SoundDef;
            itemOn = sfx_vol;
            S_StartSound(nullptr, sfx_swtchn);
            return true;

        case KEY_F5: // Detail toggle
            M_ChangeDetail(0);
            S_StartSound(nullptr, sfx_swtchn);
            return true;

        case KEY_F6: // Quicksave
            S_StartSound(nullptr, sfx_swtchn);
            M_QuickSave();
            return true;

        case KEY_F7: // End game
            S_StartSound(nullptr, sfx_swtchn);
            M_EndGame(0);
            return true;

        case KEY_F8: // Toggle messages
            M_ChangeMessages(0);
            S_StartSound(nullptr, sfx_swtchn);
            return true;

        case KEY_F9: // Quickload
            S_StartSound(nullptr, sfx_swtchn);
            M_QuickLoad();
            return true;

        case KEY_F10: // Quit DOOM
            S_StartSound(nullptr, sfx_swtchn);
            M_QuitDOOM(0);
            return true;

        case KEY_F11: // gamma toggle
            M_EditSettings().usegamma++;
            if (M_Settings().usegamma > 4)
                M_EditSettings().usegamma = 0;
            players[G_Session().consoleplayer].message = gammamsg[M_Settings().usegamma];
            I_SetPalette(W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE));
            return true;
        }


    // Pop-up menu?
    if (!menuactive) {
        if (ch == KEY_ESCAPE) {
            M_StartControlPanel();
            S_StartSound(nullptr, sfx_swtchn);
            return true;
        }
        return false;
    }


    // Keys usable within menu
    switch (ch) {
    case KEY_DOWNARROW:
        do {
            if (itemOn + 1 > currentMenu->numitems - 1)
                itemOn = 0;
            else
                itemOn++;
            S_StartSound(nullptr, sfx_pstop);
        } while (currentMenu->menuitems[itemOn].status == -1);
        return true;

    case KEY_UPARROW:
        do {
            if (!itemOn)
                itemOn = currentMenu->numitems - 1;
            else
                itemOn--;
            S_StartSound(nullptr, sfx_pstop);
        } while (currentMenu->menuitems[itemOn].status == -1);
        return true;

    case KEY_LEFTARROW:
        if (currentMenu->menuitems[itemOn].routine && currentMenu->menuitems[itemOn].status == 2) {
            S_StartSound(nullptr, sfx_stnmov);
            currentMenu->menuitems[itemOn].routine(0);
        }
        return true;

    case KEY_RIGHTARROW:
        if (currentMenu->menuitems[itemOn].routine && currentMenu->menuitems[itemOn].status == 2) {
            S_StartSound(nullptr, sfx_stnmov);
            currentMenu->menuitems[itemOn].routine(1);
        }
        return true;

    case KEY_ENTER:
        if (currentMenu->menuitems[itemOn].routine && currentMenu->menuitems[itemOn].status) {
            currentMenu->lastOn = itemOn;
            if (currentMenu->menuitems[itemOn].status == 2) {
                currentMenu->menuitems[itemOn].routine(1); // right arrow
                S_StartSound(nullptr, sfx_stnmov);
            } else {
                currentMenu->menuitems[itemOn].routine(itemOn);
                S_StartSound(nullptr, sfx_pistol);
            }
        }
        return true;

    case KEY_ESCAPE:
        currentMenu->lastOn = itemOn;
        M_ClearMenus();
        S_StartSound(nullptr, sfx_swtchx);
        return true;

    case KEY_BACKSPACE:
        currentMenu->lastOn = itemOn;
        if (currentMenu->prevMenu) {
            currentMenu = currentMenu->prevMenu;
            itemOn = currentMenu->lastOn;
            S_StartSound(nullptr, sfx_swtchn);
        }
        return true;

    default:
        for (i = itemOn + 1; i < currentMenu->numitems; i++)
            if (currentMenu->menuitems[i].alphaKey == ch) {
                itemOn = i;
                S_StartSound(nullptr, sfx_pstop);
                return true;
            }
        for (i = 0; i <= itemOn; i++)
            if (currentMenu->menuitems[i].alphaKey == ch) {
                itemOn = i;
                S_StartSound(nullptr, sfx_pstop);
                return true;
            }
        break;
    }

    return false;
}


//
// M_StartControlPanel
//
void M_StartControlPanel()
{
    // intro might call this repeatedly
    if (menuactive)
        return;

    menuactive = true;
    currentMenu = &MainDef;       // JDC
    itemOn = currentMenu->lastOn; // JDC
}


//
// M_Drawer
// Called after the view has been rendered,
// but before it has been blitted.
//
void M_Drawer()
{
    inhelpscreens = false;

    // A network game in trouble: what, at the bottom right (above the
    // status bar), whatever else is on screen.
    if (const std::string trouble = I_NetTrouble(); !trouble.empty())
        M_WriteText(320 - 4 - M_StringWidth(trouble.c_str()), 168 - 10, trouble.c_str());
    // NET STATS: at the top right (under the FPS counter's three lines).
    int statsY = M_ShowFps() ? 2 + 3 * 9 : 2;
    for (const std::string& line : I_NetStats()) {
        M_WriteText(320 - 4 - M_StringWidth(line.c_str()), statsY, line.c_str());
        statsY += 9;
    }

    // Horizontally and vertically centre the message, one line at a time.
    if (messageToPrint) {
        int y = 100 - M_StringHeight(messageString) / 2;
        const char* line = messageString;
        while (*line) {
            const char* newline = std::strchr(line, '\n');
            const std::size_t length = newline ? newline - line : std::strlen(line);
            const std::string text(line, length);
            M_WriteText(160 - M_StringWidth(text.c_str()) / 2, y, text.c_str());
            y += SHORT(HU_FontChar(0)->height);
            line += newline ? length + 1 : length;
        }
        return;
    }

    if (!menuactive)
        return;

    if (currentMenu->routine)
        currentMenu->routine(); // call Draw routine

    // DRAW MENU
    const int x = currentMenu->x;
    int y = currentMenu->y;
    for (int i = 0; i < currentMenu->numitems; i++) {
        if (const char* label = currentMenu->menuitems[i].label) {
            // Big, as id's pictures; small when that would not fit (a long
            // episode name from UMAPINFO).
            if (x + M_StringWidth(label, kBigText) <= ORIGWIDTH + WIDESCREENDELTA)
                M_WriteText(x, y + 1, label, kBigText);
            else
                M_WriteText(x, y + 4, label);
        } else if (currentMenu->menuitems[i].name[0])
            V_DrawPatchDirect(x, y, 0,
                              W_CacheLumpNameAs<patch_t>(currentMenu->menuitems[i].name, PU_CACHE));
        y += currentMenu->lineHeight;
    }


    // DRAW SKULL
    V_DrawPatchDirect(x + SKULLXOFF, currentMenu->y - 5 + itemOn * currentMenu->lineHeight, 0,
                      W_CacheLumpNameAs<patch_t>(skullName[whichSkull], PU_CACHE));
}


//
// M_ClearMenus
//
static void M_ClearMenus()
{
    menuactive = false;
    // if (!netgame && usergame && paused)
    //       sendpause = true;
}


//
// M_SetupNextMenu
//
static void M_SetupNextMenu(menu_t* menudef)
{
    currentMenu = menudef;
    itemOn = currentMenu->lastOn;
}


//
// M_Ticker
//
int M_DisplayKey()
{
    return menuactive ? 1 + whichSkull + 2 * messageToPrint : 0;
}

void M_Ticker()
{
    if (--skullAnimCounter <= 0) {
        whichSkull ^= 1;
        skullAnimCounter = 8;
    }
}


//
// M_Init
//
void M_Init()
{
    currentMenu = &MainDef;
    menuactive = false;
    itemOn = currentMenu->lastOn;
    whichSkull = 0;
    skullAnimCounter = 10;
    screenSize = M_Settings().screenblocks - 3;
    messageToPrint = 0;
    messageString = nullptr;
    messageLastMenuActive = menuactive;
    quickSaveSlot = -1;

    // Here we could catch other version dependencies,
    //  like HELP1/2, and four episodes.


    switch (D_Game().gamemode) {
    case commercial:
        // This is used because DOOM 2 had only one HELP
        //  page. I use CREDIT as second page now, but
        //  kept this hack for educational purposes.
        MainMenu[readthis] = MainMenu[quitdoom];
        MainDef.numitems--;
        MainDef.y += 8;
        NewDef.prevMenu = &MainDef;
        ReadDef1.routine = M_DrawReadThis1;
        ReadDef1.x = 330;
        ReadDef1.y = 165;
        ReadMenu1[0].routine = M_FinishReadThis;
        break;
    case shareware:
        // Episode 2 and 3 are handled,
        //  branching to an ad screen.
    case registered:
        // We need to remove the fourth episode.
        EpiDef.numitems--;
        break;
    case retail:
        // We are fine.
    default:
        break;
    }
    if (D_Game().gamemode == commercial)
        EpiDef.numitems = 0; // Doom II: no episodes of its own

    // UMAPINFO's episodes: replacing the original ones after a clear,
    // added to them otherwise. Its graphics when it has all of them, its
    // names in the HUD font otherwise.
    const std::vector<EpisodeInfo>& episodes = G_UmapinfoEpisodes();
    if (!episodes.empty() || G_UmapinfoEpisodesReplace()) {
        static std::vector<std::string> labels;
        PER_GAME(labels);
        labels.clear();
        if (G_UmapinfoEpisodesReplace())
            EpiDef.numitems = 0;
        bool pictures = true;
        for (const EpisodeInfo& e : episodes)
            pictures = pictures && !e.pic.empty() && W_CheckNumForName(e.pic.c_str()) >= 0;
        labels.reserve(episodes.size());
        for (const EpisodeInfo& e : episodes) {
            int episode = 0;
            int map = 0;
            if (EpiDef.numitems >= kMaxEpisodes || !G_ParseMapName(e.firstMap, episode, map))
                continue;
            labels.push_back(e.name);
            menuitem_t& item = EpisodeMenu[EpiDef.numitems];
            item = {1, pictures ? e.pic.c_str() : "", M_Episode, e.key,
                    pictures ? nullptr : labels.back().c_str()};
            episodeStart[EpiDef.numitems][0] = D_Game().gamemode == commercial ? 1 : episode;
            episodeStart[EpiDef.numitems][1] = map;
            ++EpiDef.numitems;
        }
    }
}


//
// M_SelectedItem
// Name of the highlighted menu item (its text label, or the graphic's lump
// name), or "" when no menu is open. Used by scripted tests.
//
bool M_MenuActive()
{
    return menuactive;
}

bool M_InHelpScreens()
{
    return inhelpscreens;
}

const char* M_SelectedItem()
{
    if (!menuactive || !currentMenu || itemOn < 0 || itemOn >= currentMenu->numitems)
        return "";
    const menuitem_t& item = currentMenu->menuitems[itemOn];
    return item.label ? item.label : item.name;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(messageRoutine, menuactive, OptionsDef, screenSize, tempstring, whichSkull, currentMenu,
         detailNames, EpisodeMenu, messageText, NewGameMenu, OptionsMenu, episodeStart,
         inhelpscreens, messageString, quickSaveSlot, saveCharIndex, saveOldString, messageToPrint,
         savegamestrings, saveStringEnter, skullAnimCounter, messageNeedsInput,
         messageLastMenuActive, epi, EpiDef, itemOn, NewDef, PspDef, LoadDef, MainDef, PspMenu,
         SaveDef, gammamsg, LoadMenu, MainMenu, msgNames, ReadDef1, ReadDef2, SaveMenu, saveSlot,
         SoundDef, endstring, ReadMenu1, ReadMenu2, skullName, SoundMenu);

} // namespace engine
