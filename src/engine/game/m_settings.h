// SPDX-License-Identifier: GPL-2.0-or-later
//
// The player's settings: everything default.cfg keeps (volumes, display
// and PSP options, key, mouse, joystick and gamepad bindings, chat
// macros). The names are the variables the original code used.
//
// The engine reads them through M_Settings(). Only the code whose job is
// to change a setting writes through M_EditSettings(): the config file
// (m_misc.cpp), the menus, and the few game keys that adjust one (volume,
// gamma, screen size, messages).
//
#pragma once

#include "core/doomdef.h"
#include "core/dstrings.h"
#include "platform/Platform.h"

namespace engine {

struct Settings
{
    // Sound
    int snd_SfxVolume = 15;   // 0-15
    int snd_MusicVolume = 15; // 0-15
    int numChannels = 0;      // sound effects playing at once
    // The music (SETTINGS: SOUND): 1 a SoundFont (snd_soundfont: a .sf2 in
    // WADS/SOUNDFONTS/, "" the one built in), 0 the OPL chip: snd_opl, "OPL2"
    // (as on a Sound Blaster: 9 voices, mono), "OPL3" (DMX's own: 18, stereo),
    // "DMXOPL3" (the OPL3 with DMXOPL3's instruments, built in), or a .op2
    // bank in WADS/SOUNDFONTS/ (on the OPL3). A mod's own instruments are kept.
    int snd_music = 1;
    const char* snd_opl = "OPL2";
    const char* snd_soundfont = "";
    // The reverb: 0 off, 1 on the music, 2 on all sound; how loud, how big
    // a room, how bright (1..10).
    int snd_reverb = 0;
    int snd_reverb_amount = 4;
    int snd_reverb_room = 5;
    int snd_reverb_bright = 6;

    // Display
    int screenblocks = 0;  // HUD: kHudStatusBar or kHudFullScreen (Doom's view size)
    int hud_style = 0;     // the whole screen's: kHudCorners, kHudLine, kHudNone or kHudWads
    int hud_size = 100;    // its size, in percent
    int hud_face = 1;      // the status bar's face there too
    int minimap = 0;       // MINIMAP: kMinimapOff, at the top left or right
    int minimap_size = 1;  // its SIZE: kMinimapSizes'
    int minimap_shape = 0; // its SHAPE: kMinimapSquare or kMinimapCircle
    int minimap_zoom = 1;  // its ZOOM: kMinimapZooms'
    int detailLevel = 0;   // 0 high, 1 low (software renderer)
    int usegamma = 0;      // 0-4
    int showMessages = 0;
    int video_keep_aspect =
        0; // SCREEN: 0 FULL (4:3 stretched to the screen), 1 4:3, 2 WIDE, 3 NATIVE
    int video_smooth = 1;
    int video_crosshair = 0;       // CROSSHAIR: 0 off; 1-5 its colour (M_CrosshairNames)
    int video_crosshair_shape = 0; // its SHAPE (M_CrosshairShapeName)
    // FRAME RATE: 0 35 (a frame a tic, as Doom draws), 1 60 (frames between
    // the tics too, what moves drawn part way: render/r_interp).
    int video_interpolate = 0;
    // GRAPHICS: DRAW DISTANCE: 0 FULL (all of it, as Doom), 1 FAR, 2 MEDIUM,
    // 3 NEAR: the view stops there, fading to black before it, whichever
    // renderer draws it; with AUTO, the nearest AUTO goes (FULL: not nearer).
    // (4, AUTO before AUTO was a row of its own: read as AUTO on, at
    // video_auto_limit's distance: M_LoadDefaults.)
    int video_draw_distance = 0;
    // GRAPHICS: AUTO (render/r_quality): the frame rate it keeps
    // (video_auto_fps) by steps taken while below it: DETAIL LOW
    // (video_auto_detail), nearer (to DRAW DISTANCE), SMALLER
    // (video_auto_smaller: NATIVE's software view at WIDE's frame). Drawing
    // only.
    int video_auto = 0;
    int video_auto_fps = 25;
    int video_auto_detail = 1;
    int video_auto_smaller = 0;
    int video_hardware = 1; // 3D view on the graphics hardware
    int video_show_fps = 0;
    int video_hw_test = 0; // hardware renderer test modes (r_hw.cpp)
    // The debug options (the launcher's SETTINGS): HW TEST in the game's
    // CONTROLS menu (off, hidden and without effect: read it through
    // M_HwTest()), and where the time goes under SHOW FPS. Off unless set.
    int debug_options = 0;
    // doom.log on the Memory Stick (SETTINGS: LOGGING; PSP/PSPDOOM/DEBUG/):
    // what happened, for finding problems; off (unless set), nothing is
    // written there.
    int debug_logging = 0;
    // The launcher's CACHE: how much of the Memory Stick the cache may take
    // (MB; 0: no limit), the files used longest ago let go past it.
    int cache_limit_mb = 256;

    // The launcher's SETTINGS: music from a WAD you have (its path under
    // the data directory; "" none) and which of its songs (the lump's
    // name), and Doom's menu sounds as you move and choose.
    int launcher_music = 1; // (off: silent, the WAD and song kept)
    const char* launcher_music_wad = "";
    const char* launcher_music_song = "";
    int launcher_sounds = 1;
    // SETTINGS: LAUNCHER: AUTO CHECK: a newer version looked for once a day
    // as the launcher starts (where the Wi-Fi connects by itself: WI-FI AUTO
    // and one remembered), said by the version (launcher/update).
    int launcher_update_check = 1;
    // SETTINGS: LAUNCHER: the launcher's own SCREEN and SMOOTHING, apart
    // from the game's (video_keep_aspect, video_smooth): its frame (the
    // same choices: NATIVE, the display's own size at a whole-number scale)
    // and its pixels as the frame is scaled up (I_ApplyVideoOptions).
    int launcher_screen = 3; // kScreenNative
    int launcher_smooth = 0;
    // Its font: "" the first game's, "*" each game's own, else a WAD's.
    const char* launcher_font_wad = "";
    // SETTINGS: MULTIPLAYER: this player's icon in network games (a PNG
    // under the data directory, icons/...; "" none: the colour's).
    const char* player_icon = "";
    // SETTINGS: MULTIPLAYER: the name others see ("" the system's nickname).
    const char* player_name = "";
    // ONLINE: the tab it opens on, the last used (0 AD-HOC, 1 NETWORK,
    // 2 LIST, 3 INTERNET, 4 MANUAL), and MANUAL's address (join_address).
    int join_tab = 0;
    // A network game started from ONLINE: back there when it ends (the
    // launcher starts anew), 1 searching again (joined), 2 not (hosted); 0 the
    // game list. Used once.
    int online_return = 0;
    // GAMES FOUND on the internet, its FILTER: PLAYERS (0 ALL, 1 EMPTY, 2 WITH
    // PLAYERS), GAMES (0 ALL, 1 PLAYABLE, 2 OTHER RULES, 3 MISSING MODS,
    // 4 LEGACY) and MOST LAG (0 ANY PING, else under 50, 100, 150, 250 ms).
    int found_players = 0;
    int found_games = 1;
    int found_ping = 0;
    // GET MODS: BEST's FILTER (launcher/getmods/archive.h: ModFilter).
    int mods_game = 0;
    int mods_length = 0;
    int mods_years = 0;
    int mods_show = 0;
    int mods_sort = 0;
    int mods_type = 0; // (every tab's: BEST, SEARCH, MY MODS)
    // Network games: ping and packets a second at the top right (OPTIONS:
    // MULTIPLAYER: NET STATS).
    int net_stats = 0;
    const char* join_address = "";
    // Wi-Fi (OPTIONS: MULTIPLAYER: WI-FI): 0 AUTO, the connection last used
    // (wifi_name, its name in the system's Network Settings) without the
    // system's dialog, the dialog if it is not reachable; 1 ASK, the
    // dialog every time.
    int wifi_ask = 0;
    const char* wifi_name = "";

    // Keyboard, mouse and joystick (the original controls)
    int key_right = 0;
    int key_left = 0;
    int key_up = 0;
    int key_down = 0;
    int key_strafeleft = 0;
    int key_straferight = 0;
    int key_fire = 0;
    int key_use = 0;
    int key_strafe = 0;
    int key_speed = 0;
    int mousebfire = 0;
    int mousebstrafe = 0;
    int mousebforward = 0;
    int mouseSensitivity = 0;
    int joybfire = 0;
    int joybstrafe = 0;
    int joybuse = 0;
    int joybspeed = 0;

    // Gamepad: the key each button sends in play, and the analog stick.
    // KEY BINDINGS' WEAPON SELECT: the button (PadButton's bit index) that,
    // held, has two others choose a weapon (its tap: its own action); -1:
    // none. Those two: the previous and the next weapon (L and R).
    int weapon_select_button = -1;
    int weapon_select_prev = 8; // L
    int weapon_select_next = 9; // R
    int pad_bindings[platform::kPadButtonCount] = {
        KEY_UPARROW,    // Up
        KEY_DOWNARROW,  // Down
        KEY_LEFTARROW,  // Left
        KEY_RIGHTARROW, // Right
        ' ',            // South (Cross): use
        KEY_WEAPPREV,   // East (Circle)
        KEY_RCTRL,      // West (Square): fire
        KEY_WEAPNEXT,   // North (Triangle)
        ',',            // L: strafe left
        '.',            // R: strafe right
        KEY_ESCAPE,     // Start: menu
        KEY_TAB,        // Select: automap
    };
    int joy_turn_sensitivity = 100; // percent
    int joy_move_sensitivity = 100; // percent
    int joy_dead_zone = 22;         // DEAD ZONE: the stick's push ignored round its centre, percent
    int net_prediction = 1; // PREDICTION: a network game's own moves shown at once (play/p_predict)
    int always_run = 1;
    int joy_stick_mode = 0; // STICK: 0 MOVE + TURN, 1 MOVE + STRAFE, 2 OFF (M_StickName)

    // Chat macros (multiplayer)
    const char* chat_macros[10] = {
        HUSTR_CHATMACRO0, HUSTR_CHATMACRO1, HUSTR_CHATMACRO2, HUSTR_CHATMACRO3, HUSTR_CHATMACRO4,
        HUSTR_CHATMACRO5, HUSTR_CHATMACRO6, HUSTR_CHATMACRO7, HUSTR_CHATMACRO8, HUSTR_CHATMACRO9};
};

namespace settings_internal {
// Read it through M_Settings(), change it through M_EditSettings().
extern Settings g_settings;
} // namespace settings_internal

inline const Settings& M_Settings()
{
    return settings_internal::g_settings;
}

inline Settings& M_EditSettings()
{
    return settings_internal::g_settings;
}

// SHOW FPS: the frame rate at the top right (HU_DrawPerf).
inline bool M_ShowFps()
{
    return M_Settings().video_show_fps != 0;
}

// STICK's choices (joy_stick_mode): what the analog stick's left and
// right do (up and down walk), or nothing.
constexpr int kStickMoveTurn = 0;
constexpr int kStickMoveStrafe = 1;
constexpr int kStickOff = 2;
constexpr int kStickChoices = 3;
inline const char* M_StickName(int mode)
{
    static const char* const kNames[kStickChoices] = {"MOVE + TURN", "MOVE + STRAFE", "OFF"};
    return kNames[mode >= 0 && mode < kStickChoices ? mode : 0];
}

// HUD's choices (screenblocks, Doom's two largest view sizes): the status
// bar under the view, or the view on the whole screen with the data over it.
constexpr int kHudStatusBar = 10;
constexpr int kHudFullScreen = 11;
// With the status bar, the view smaller in Doom's border: its sizes 3 to 10
// (10: the frame's width).
constexpr int kViewSizeLeast = 3;
// How that data is laid out (hud_style), and its size (hud_size), in percent.
constexpr int kHudCorners = 0;
constexpr int kHudLine = 1;
constexpr int kHudNone =
    2; // nothing over the view: only the weapon (the automap's status bar kept)
constexpr int kHudWads = 3; // the WAD's own full-screen HUD (SBARDEF), where it has one
constexpr int kHudSizeLeast = 75, kHudSizeMost = 150, kHudSizeStep = 25;

// MINIMAP's choices (minimap): off, or the corner it is in; its SIZE
// (minimap_size), its height and width in the frame's pixels; its SHAPE.
constexpr int kMinimapOff = 0, kMinimapLeft = 1, kMinimapRight = 2;
constexpr int kMinimapSizes[] = {64, 88, 112};
constexpr int kMinimapSquare = 0, kMinimapCircle = 1;
// Its ZOOM (minimap_zoom): the map units a pixel of it shows (the automap
// starts at 5).
constexpr int kMinimapZooms[] = {14, 22, 32};

// SCREEN (video_keep_aspect, and the launcher's: launcher_screen): 0 FULL,
// 1 4:3, and the wider frame, WIDE; NATIVE, the display's own pixels.
constexpr int kScreenWide = 2;
constexpr int kScreenNative = 3;
// A SCREEN's name, and the next or the one before (`turn`): 4:3, WIDE,
// NATIVE, FULL in turn, round.
inline const char* M_ScreenName(int screen)
{
    static const char* const kNames[] = {"FULL", "4:3", "WIDE", "NATIVE"};
    return kNames[screen < 0 || screen > kScreenNative ? 0 : screen];
}
inline int M_TurnScreen(int screen, int turn)
{
    static constexpr int kOrder[] = {1, kScreenWide, kScreenNative, 0};
    constexpr int kCount = 4;
    int at = 0;
    while (at < kCount && kOrder[at] != screen)
        ++at;
    return kOrder[((at % kCount) + (turn > 0 ? 1 : kCount - 1)) % kCount];
}

// CROSSHAIR's SHAPE (video_crosshair_shape).
constexpr int kCrosshairShapes = 7;
inline const char* M_CrosshairShapeName(int shape)
{
    static const char* const kNames[kCrosshairShapes] = {"CROSS",  "SMALL CROSS", "DOT",  "X",
                                                         "CIRCLE", "OPEN CROSS",  "ARROW"};
    return kNames[shape >= 0 && shape < kCrosshairShapes ? shape : 0];
}

// CROSSHAIR's choices (video_crosshair): OFF, then its colours.
constexpr int kCrosshairChoices = 6;
inline const char* M_CrosshairName(int choice)
{
    static const char* const kNames[kCrosshairChoices] = {"OFF",    "RED",  "GREEN",
                                                          "YELLOW", "BLUE", "WHITE"};
    return kNames[choice >= 0 && choice < kCrosshairChoices ? choice : 0];
}

// Settings changed, told to those that apply them: whoever changes one (a
// settings row, a game key) says which group; whoever applies them (the
// video, at I_InitGraphics) listens, once (asked again: as it was). The
// menus so never apply what they change, and every screen that shows a row
// has it applied the same, the launcher's as the game's.
enum class SettingGroup
{
    Video,    // SCREEN, SMOOTHING, GAMMA, FRAME RATE: I_ApplyVideoOptions
    Controls, // DEAD ZONE: sys/i_input
};
void M_ListenSettings(SettingGroup group, void (*apply)());
void M_SettingsChanged(SettingGroup group);

// The hardware renderer's test mode (0: off, as when the debug options are
// not allowed).
inline int M_HwTest()
{
    return M_Settings().debug_options ? M_Settings().video_hw_test : 0;
}

} // namespace engine
