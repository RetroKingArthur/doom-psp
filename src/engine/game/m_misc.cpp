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
//
// $Log:$
//
// DESCRIPTION:
//	Main loop menu stuff.
//	Default Config File.
//	PCX Screenshots.
//
//-----------------------------------------------------------------------------

#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <cstdlib>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <deque>


#include "core/doomdef.h"
#include "core/per_game.h"

#include "game/d_files.h"
#include "core/z_zone.h"

#include "core/m_swap.h"
#include "core/m_argv.h"

#include "wad/w_wad.h"

#include "sys/i_system.h"
#include "sys/i_video.h"
#include "sys/i_input.h"
#include "render/v_video.h"

#include "ui/hu_stuff.h"

// State.
#include "core/doomstat.h"

// Data.
#include "core/dstrings.h"

#include "game/m_misc.h"
#include "game/g_game.h"
#include "ui/m_menu.h"
#include "render/r_state.h"
#include "render/r_main.h"
#include "sound/s_sound.h"
#include "sys/i_sound.h"
#include "game/m_settings.h"
#include "game/g_session.h"

namespace engine {


// File-private functions used before their definition.

//
// M_DrawText
// Returns the final X coordinate
// HU_Init must have been called to init the font
//

//
// M_WriteFile
//
boolean M_WriteFile(char const* name, const void* source, int length)
{
    auto file = platform::fileSystem().open(name, platform::File::Mode::Write);
    if (!file)
        return false;
    return file->write(source, static_cast<size_t>(length)) == static_cast<size_t>(length);
}


//
// M_ReadFile
//
int M_ReadFile(char const* name, byte** buffer)
{
    auto file = platform::fileSystem().open(name, platform::File::Mode::Read);
    if (!file)
        I_Error("Couldn't read file %s", name);

    const int length = static_cast<int>(file->size());
    byte* buf = Z_NewArray<byte>(length, PU_STATIC);
    if (!file->readExact(buf, static_cast<size_t>(length)))
        I_Error("Couldn't read file %s", name);

    *buffer = buf;
    return length;
}


//
// DEFAULTS
//
static int usemouse;
static int usejoystick;


// machine-independent sound params


//
// Configuration settings, persisted in default.cfg as "name value" lines.
// Integer and string settings are kept apart so string pointers never have
// to be smuggled through int slots as in the original code.
//
namespace {

struct IntSetting
{
    const char* name;
    int* location;
    int defaultvalue;
};

struct StringSetting
{
    const char* name;
    const char** location;
    const char* defaultvalue;
};

const IntSetting intSettings[] = {
    {"mouse_sensitivity", &M_EditSettings().mouseSensitivity, 5},
    {"sfx_volume", &M_EditSettings().snd_SfxVolume, 8},
    {"music_volume", &M_EditSettings().snd_MusicVolume, 8},
    {"show_messages", &M_EditSettings().showMessages, 1},

    {"key_right", &M_EditSettings().key_right, KEY_RIGHTARROW},
    {"key_left", &M_EditSettings().key_left, KEY_LEFTARROW},
    {"key_up", &M_EditSettings().key_up, KEY_UPARROW},
    {"key_down", &M_EditSettings().key_down, KEY_DOWNARROW},
    {"key_strafeleft", &M_EditSettings().key_strafeleft, ','},
    {"key_straferight", &M_EditSettings().key_straferight, '.'},
    {"key_fire", &M_EditSettings().key_fire, KEY_RCTRL},
    {"key_use", &M_EditSettings().key_use, ' '},
    {"key_strafe", &M_EditSettings().key_strafe, KEY_RALT},
    {"key_speed", &M_EditSettings().key_speed, KEY_RSHIFT},

    {"use_mouse", &usemouse, 0},
    {"mouseb_fire", &M_EditSettings().mousebfire, 0},
    {"mouseb_strafe", &M_EditSettings().mousebstrafe, 1},
    {"mouseb_forward", &M_EditSettings().mousebforward, 2},

    {"use_joystick", &usejoystick, 1},
    {"joyb_fire", &M_EditSettings().joybfire, 0},
    {"joyb_strafe", &M_EditSettings().joybstrafe, 1},
    {"joyb_use", &M_EditSettings().joybuse, 3},
    {"joyb_speed", &M_EditSettings().joybspeed, 2},

    {"screenblocks", &M_EditSettings().screenblocks, kHudStatusBar},
    {"hud_style", &M_EditSettings().hud_style, kHudCorners},
    {"hud_size", &M_EditSettings().hud_size, 100},
    {"hud_face", &M_EditSettings().hud_face, 1},
    {"minimap", &M_EditSettings().minimap, kMinimapOff},
    {"minimap_size", &M_EditSettings().minimap_size, 1},
    {"minimap_shape", &M_EditSettings().minimap_shape, kMinimapSquare},
    {"minimap_zoom", &M_EditSettings().minimap_zoom, 1},
    {"detaillevel", &M_EditSettings().detailLevel, 0},
    {"snd_channels", &M_EditSettings().numChannels, 8},
    {"snd_music", &M_EditSettings().snd_music, 1},
    {"snd_reverb", &M_EditSettings().snd_reverb, 0},
    {"snd_reverb_amount", &M_EditSettings().snd_reverb_amount, 4},
    {"snd_reverb_room", &M_EditSettings().snd_reverb_room, 5},
    {"snd_reverb_bright", &M_EditSettings().snd_reverb_bright, 6},
    {"usegamma", &M_EditSettings().usegamma, 0},

    // PSP display
    {"video_keep_aspect", &M_EditSettings().video_keep_aspect, 0},
    {"video_smooth", &M_EditSettings().video_smooth, 1},
    {"video_crosshair", &M_EditSettings().video_crosshair, 0},
    {"video_crosshair_shape", &M_EditSettings().video_crosshair_shape, 0},
    {"video_interpolate", &M_EditSettings().video_interpolate, 0},
    {"video_draw_distance", &M_EditSettings().video_draw_distance, 0},
    {"video_auto", &M_EditSettings().video_auto, 0},
    {"video_auto_fps", &M_EditSettings().video_auto_fps, 25},
    {"video_auto_detail", &M_EditSettings().video_auto_detail, 1},
    {"video_auto_smaller", &M_EditSettings().video_auto_smaller, 0},
    {"video_hardware", &M_EditSettings().video_hardware, 1},
    {"video_show_fps", &M_EditSettings().video_show_fps, 0},
    {"video_hw_test", &M_EditSettings().video_hw_test, 0},
    {"debug_options", &M_EditSettings().debug_options, 0},
    {"debug_logging", &M_EditSettings().debug_logging, 0},
    {"cache_limit_mb", &M_EditSettings().cache_limit_mb, 256},
    {"join_tab", &M_EditSettings().join_tab, 0},
    {"online_return", &M_EditSettings().online_return, 0},
    {"found_players", &M_EditSettings().found_players, 0},
    {"found_games", &M_EditSettings().found_games, 1},
    {"found_ping", &M_EditSettings().found_ping, 0},
    {"mods_game", &M_EditSettings().mods_game, 0},
    {"mods_length", &M_EditSettings().mods_length, 0},
    {"mods_years", &M_EditSettings().mods_years, 0},
    {"mods_show", &M_EditSettings().mods_show, 0},
    {"mods_sort", &M_EditSettings().mods_sort, 0},
    {"mods_type", &M_EditSettings().mods_type, 0},
    {"net_stats", &M_EditSettings().net_stats, 0},
    {"wifi_ask", &M_EditSettings().wifi_ask, 0},
    {"launcher_sounds", &M_EditSettings().launcher_sounds, 1},
    {"launcher_music", &M_EditSettings().launcher_music, 1},
    {"launcher_update_check", &M_EditSettings().launcher_update_check, 1},
    {"launcher_screen", &M_EditSettings().launcher_screen, 3},
    {"launcher_smooth", &M_EditSettings().launcher_smooth, 0},

    // Gamepad: key sent by each button while playing.
    {"weapon_select_button", &M_EditSettings().weapon_select_button, -1},
    {"weapon_select_prev", &M_EditSettings().weapon_select_prev, 8},
    {"weapon_select_next", &M_EditSettings().weapon_select_next, 9},
    {"pad_up", &M_EditSettings().pad_bindings[0], KEY_UPARROW},
    {"pad_down", &M_EditSettings().pad_bindings[1], KEY_DOWNARROW},
    {"pad_left", &M_EditSettings().pad_bindings[2], KEY_LEFTARROW},
    {"pad_right", &M_EditSettings().pad_bindings[3], KEY_RIGHTARROW},
    {"pad_cross", &M_EditSettings().pad_bindings[4], ' '},
    {"pad_circle", &M_EditSettings().pad_bindings[5], KEY_WEAPPREV},
    {"pad_square", &M_EditSettings().pad_bindings[6], KEY_RCTRL},
    {"pad_triangle", &M_EditSettings().pad_bindings[7], KEY_WEAPNEXT},
    {"pad_ltrigger", &M_EditSettings().pad_bindings[8], ','},
    {"pad_rtrigger", &M_EditSettings().pad_bindings[9], '.'},
    {"pad_start", &M_EditSettings().pad_bindings[10], KEY_ESCAPE},
    {"pad_select", &M_EditSettings().pad_bindings[11], KEY_TAB},
    {"joy_turn_sensitivity", &M_EditSettings().joy_turn_sensitivity, 100},
    {"joy_move_sensitivity", &M_EditSettings().joy_move_sensitivity, 100},
    {"joy_dead_zone", &M_EditSettings().joy_dead_zone, 22},
    {"net_prediction", &M_EditSettings().net_prediction, 1},
    {"always_run", &M_EditSettings().always_run, 1},
    {"joy_stick_mode", &M_EditSettings().joy_stick_mode, 0},
};

const StringSetting stringSettings[] = {
    {"chatmacro0", &M_EditSettings().chat_macros[0], HUSTR_CHATMACRO0},
    {"chatmacro1", &M_EditSettings().chat_macros[1], HUSTR_CHATMACRO1},
    {"chatmacro2", &M_EditSettings().chat_macros[2], HUSTR_CHATMACRO2},
    {"chatmacro3", &M_EditSettings().chat_macros[3], HUSTR_CHATMACRO3},
    {"chatmacro4", &M_EditSettings().chat_macros[4], HUSTR_CHATMACRO4},
    {"chatmacro5", &M_EditSettings().chat_macros[5], HUSTR_CHATMACRO5},
    {"chatmacro6", &M_EditSettings().chat_macros[6], HUSTR_CHATMACRO6},
    {"chatmacro7", &M_EditSettings().chat_macros[7], HUSTR_CHATMACRO7},
    {"chatmacro8", &M_EditSettings().chat_macros[8], HUSTR_CHATMACRO8},
    {"chatmacro9", &M_EditSettings().chat_macros[9], HUSTR_CHATMACRO9},
    {"snd_soundfont", &M_EditSettings().snd_soundfont, ""},
    {"snd_opl", &M_EditSettings().snd_opl, "OPL2"},
    {"launcher_music_wad", &M_EditSettings().launcher_music_wad, ""},
    {"launcher_music_song", &M_EditSettings().launcher_music_song, ""},
    {"launcher_font_wad", &M_EditSettings().launcher_font_wad, ""},
    {"player_icon", &M_EditSettings().player_icon, ""},
    {"player_name", &M_EditSettings().player_name, ""},
    {"join_address", &M_EditSettings().join_address, ""},
    {"wifi_name", &M_EditSettings().wifi_name, ""}};

std::string defaultfile;
// What M_LoadDefaults found: the file, and how many settings it lacked.
bool defaultsFound = false;
int defaultsMissing = 0;
// The configuration as the file holds it (read, or last written): saving
// the same again writes nothing. (Menus save as they close, changed or
// not; on the PSP every write is the Memory Stick's.)
std::string savedDefaults;

// The texts read from the file: the settings point into them.
std::deque<std::string> g_texts;

void ApplySetting(const std::string& name, const std::string& value)
{
    if (!value.empty() && value.front() == '"') {
        const std::string text = value.substr(1, value.find('"', 1) - 1);
        for (const StringSetting& setting : stringSettings)
            if (name == setting.name)
                *setting.location = g_texts.emplace_back(text).c_str();
        return;
    }

    const int parm = static_cast<int>(std::strtol(value.c_str(), nullptr, 0));
    for (const IntSetting& setting : intSettings)
        if (name == setting.name)
            *setting.location = parm;
}

} // namespace


//
// M_SaveDefaults
//
void M_SaveDefaults()
{
    std::string text;
    char line[160];

    for (const IntSetting& setting : intSettings) {
        std::snprintf(line, sizeof(line), "%-24s%i\n", setting.name, *setting.location);
        text += line;
    }
    for (const StringSetting& setting : stringSettings) {
        std::snprintf(line, sizeof(line), "%-24s\"%s\"\n", setting.name, *setting.location);
        text += line;
    }

    if (text == savedDefaults)
        return; // (nothing changed)
    // Can't write the file? Don't complain.
    if (M_WriteFile(defaultfile.c_str(), text.data(), static_cast<int>(text.size())))
        savedDefaults = text;
}


void M_ForEachIntSetting(const std::function<void(const char*, int, int)>& each)
{
    for (const IntSetting& setting : intSettings)
        each(setting.name, *setting.location, setting.defaultvalue);
}


//
// M_LoadDefaults
//
void M_LoadDefaults()
{
    // set everything to base values
    for (const IntSetting& setting : intSettings)
        *setting.location = setting.defaultvalue;
    for (const StringSetting& setting : stringSettings)
        *setting.location = setting.defaultvalue;

    // check for a custom default file
    const int i = M_CheckParm("-config");
    if (i && i < myargc - 1) {
        defaultfile = myargv[i + 1];
        I_Printf("\tdefault file: %s\n", defaultfile.c_str());
    } else
        defaultfile = GameFiles::settingsFile();

    // read the file in, overriding any set defaults
    auto file = platform::fileSystem().open(defaultfile, platform::File::Mode::Read);
    defaultsFound = file != nullptr;
    defaultsMissing = 0;
    if (!file)
        return; // (the launcher's installation writes it)

    std::string text(static_cast<size_t>(file->size()), '\0');
    file->readExact(text.data(), text.size());
    savedDefaults = text;

    int autoLimit = 2; // (video_auto_limit, an older build's: below)
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos)
            eol = text.size();
        const std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;

        const size_t nameEnd = line.find_first_of(" \t");
        if (nameEnd == std::string::npos)
            continue;
        const size_t valueStart = line.find_first_not_of(" \t", nameEnd);
        if (valueStart == std::string::npos)
            continue;
        size_t valueEnd = line.find_last_not_of(" \t\r");
        const std::string name = line.substr(0, nameEnd);
        const std::string value = line.substr(valueStart, valueEnd - valueStart + 1);
        if (name == "video_auto_limit")
            autoLimit = static_cast<int>(std::strtol(value.c_str(), nullptr, 0));
        ApplySetting(name, value);
    }
    // DRAW DISTANCE AUTO, before AUTO was a row of its own: AUTO on, at its
    // DOWN TO's distance (FAR to NEAR), its DETAIL step not taken (it had
    // none).
    if (M_Settings().video_draw_distance == 4) {
        M_EditSettings().video_auto = 1;
        M_EditSettings().video_auto_detail = 0;
        M_EditSettings().video_draw_distance = std::clamp(autoLimit, 1, 3);
    }
    // The settings it lacks (a newer build's): the launcher's installation adds them.
    auto has = [&text](const char* name) {
        const std::string key = name;
        for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + 1))
            if ((at == 0 || text[at - 1] == '\n') && at + key.size() < text.size() &&
                (text[at + key.size()] == ' ' || text[at + key.size()] == '\t'))
                return true;
        return false;
    };
    for (const IntSetting& setting : intSettings)
        defaultsMissing += has(setting.name) ? 0 : 1;
    for (const StringSetting& setting : stringSettings)
        defaultsMissing += has(setting.name) ? 0 : 1;
    // (Each value's range: the validation's, which checks them next. A
    // view wider than the screen, screenblocks 12 and up, once drew past
    // its buffer, a level's first frame crashing.)
}


const std::string& M_DefaultsFile()
{
    return defaultfile;
}

int* M_SettingLocation(const char* name)
{
    for (const IntSetting& setting : intSettings)
        if (std::strcmp(setting.name, name) == 0)
            return setting.location;
    return nullptr;
}

int M_SettingDefault(const char* name)
{
    for (const IntSetting& setting : intSettings)
        if (std::strcmp(setting.name, name) == 0)
            return setting.defaultvalue;
    return 0;
}

std::vector<std::string> M_SettingNames()
{
    std::vector<std::string> names;
    for (const IntSetting& setting : intSettings)
        names.emplace_back(setting.name);
    return names;
}

bool M_DefaultsFound()
{
    return defaultsFound;
}

int M_DefaultsMissing()
{
    return defaultsMissing;
}


//
// SCREEN SHOTS
//


struct pcx_t
{
    char manufacturer;
    char version;
    char encoding;
    char bits_per_pixel;

    unsigned short xmin;
    unsigned short ymin;
    unsigned short xmax;
    unsigned short ymax;

    unsigned short hres;
    unsigned short vres;

    unsigned char palette[48];

    char reserved;
    char color_planes;
    unsigned short bytes_per_line;
    unsigned short palette_type;

    char filler[58];
    unsigned char data; // unbounded
};


//
// WritePCXfile
//
static void WritePCXfile(const char* filename, byte* data, int width, int height, byte* palette)
{
    int i;
    int length;
    pcx_t* pcx;
    byte* pack;

    pcx = static_cast<pcx_t*>(Z_Malloc(width * height * 2 + 1000, PU_STATIC, nullptr));

    pcx->manufacturer = 0x0a; // PCX id
    pcx->version = 5;         // 256 color
    pcx->encoding = 1;        // uncompressed
    pcx->bits_per_pixel = 8;  // 256 color
    pcx->xmin = 0;
    pcx->ymin = 0;
    pcx->xmax = SHORT(width - 1);
    pcx->ymax = SHORT(height - 1);
    pcx->hres = SHORT(width);
    pcx->vres = SHORT(height);
    memset(pcx->palette, 0, sizeof(pcx->palette));
    pcx->color_planes = 1; // chunky image
    pcx->bytes_per_line = SHORT(width);
    pcx->palette_type = SHORT(2); // not a grey scale
    memset(pcx->filler, 0, sizeof(pcx->filler));


    // pack the image
    pack = &pcx->data;

    for (i = 0; i < width * height; i++) {
        if ((*data & 0xc0) != 0xc0)
            *pack++ = *data++;
        else {
            *pack++ = 0xc1;
            *pack++ = *data++;
        }
    }

    // write the palette
    *pack++ = 0x0c; // palette ID byte
    for (i = 0; i < 768; i++)
        *pack++ = *palette++;

    // write output file
    length = pack - reinterpret_cast<byte*>(pcx);
    M_WriteFile(filename, pcx, length);

    Z_Free(pcx);
}


//
// M_ScreenShot
//
void M_ScreenShotTo(const char* filename)
{
    // munge planar buffer to linear
    byte* linear = screens[2];
    I_ReadScreen(linear);
    // (Its rows SCREENPITCH apart: put together, SCREENWIDTH each.)
    for (int y = 1; y < SCREENHEIGHT; ++y)
        memmove(linear + y * SCREENWIDTH, linear + y * SCREENPITCH, SCREENWIDTH);

    WritePCXfile(filename, linear, SCREENWIDTH, SCREENHEIGHT,
                 W_CacheLumpNameAs<byte>("PLAYPAL", PU_CACHE));
}

void M_ScreenShot()
{
    auto& fs = platform::fileSystem();
    char lbmname[256];
    int i;

    // find a file name to save it to
    for (i = 0; i <= 99; i++) {
        std::snprintf(lbmname, sizeof(lbmname), "%sDOOM%02d.pcx", fs.saveDirectory().c_str(), i);
        if (!fs.exists(lbmname))
            break; // file doesn't exist
    }
    if (i == 100)
        I_Error("M_ScreenShot: Couldn't create a PCX");

    M_ScreenShotTo(lbmname);
    players[G_Session().consoleplayer].message = "screen shot";
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_texts, defaultfile, defaultsFound, savedDefaults, defaultsMissing, usejoystick,
         usemouse);

} // namespace engine
