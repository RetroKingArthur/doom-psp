// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_settings_page.h"

#include "core/doomdef.h"
#include "core/m_swap.h"
#include "core/per_game.h"
#include "core/sounds.h"
#include "core/z_zone.h"
#include "game/g_session.h"
#include "game/d_options.h"
#include "game/g_mapinfo.h"
#include "game/g_game.h"
#include "game/g_autosave.h"
#include "game/g_demo.h"
#include "game/g_hardcore.h"
#include "ui/m_bindings.h"
#include "ui/m_control_rows.h"
#include "ui/m_game_rows.h"
#include "ui/m_graphics_rows.h"
#include "ui/m_layout_rows.h"
#include "game/m_misc.h"
#include "game/m_settings.h"
#include "ui/m_sound_rows.h"
#include "render/r_main.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_footer.h"
#include "render/v_font.h"
#include "ui/v_popup.h"
#include "ui/v_rows.h"
#include "render/v_tabs.h"
#include "render/v_video.h"
#include "sound/s_sound.h"
#include "sys/i_sound.h"
#include "ui/hu_stuff.h"
#include "ui/m_menu.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <vector>

namespace engine {

namespace {

// A tab: its title, and its rows from the top, each with its value, and what
// changes one (turn: -1 or 1) or, for something to do, does it. To add one is
// to fill one in and add it to kTabs.
struct SettingsTab
{
    const char* title;
    std::vector<SettingRow> (*rows)();
    void (*change)(int row, int turn);
};

void openBindings(bool open);

void applyViewSize()
{
    R_ApplyViewSettings();
}

// GRAPHICS: the launcher's (ui/m_graphics_rows), seen at once; then, with
// the launcher's DEBUG OPTIONS, the hardware renderer's test mode.
constexpr const char* kHwTests[] = {"OFF",     "FINE FLOORS",   "PLAIN FLOORS", "NO OCCLUSION",
                                    "NO DRAW", "NO SKY MASK",   "GE AFTER",     "PROFILE",
                                    "NO VRAM", "COARSE FLOORS", "SAMPLE",       "COUNTERS"};
constexpr int kHwTestCount = static_cast<int>(std::size(kHwTests));

std::vector<SettingRow> graphicsRows()
{
    std::vector<SettingRow> rows = M_DescribeGraphicsRows();
    if (M_Settings().debug_options)
        rows.push_back({"HW TEST",
                        kHwTests[std::clamp(M_Settings().video_hw_test, 0, kHwTestCount - 1)],
                        "TO FIND THE HARDWARE RENDERER'S PROBLEMS"});
    return rows;
}

void changeGraphics(int index, int turn)
{
    if (index == static_cast<int>(M_DescribeGraphicsRows().size())) {
        int& test = M_EditSettings().video_hw_test;
        test = (test + turn + kHwTestCount) % kHwTestCount;
        return;
    }
    M_ChangeGraphicsRow(index, turn); // (applied by the video: M_SettingsChanged)
    applyViewSize();                  // (DETAIL)
}

// SOUND: the launcher's (ui/m_sound_rows). A .sf2 file is read into memory
// the game has taken: only the one it began with is offered here (its room
// is free again when another plays), the others in the launcher.
std::string g_gamesFont;
bool g_otherFonts = false;

std::vector<SettingRow> soundRows()
{
    std::vector<SettingRow> rows = M_DescribeSoundRows();
    if (g_otherFonts && M_Settings().snd_music && I_SoundFontProblem().empty())
        rows.front().note = "OTHER SOUNDFONTS: IN THE LAUNCHER"; // (MUSIC)
    return rows;
}

void changeSound(int index, int turn)
{
    const SoundRow row = M_SoundRows()[static_cast<std::size_t>(index)];
    std::vector<std::string> fonts;
    if (!g_gamesFont.empty())
        fonts.push_back(g_gamesFont);
    M_ChangeSoundRow(row, turn, fonts);
    if (row == SoundRow::Music)
        I_ApplyMusicBank();
}

void changeLayout(int index, int turn)
{
    M_ChangeLayoutRow(index, turn);
    applyViewSize();
}

// CONTROLS: the launcher's (ui/m_control_rows); KEY BINDINGS opens its list
// (ui/m_bindings) in place of the tabs, until the back button.
bool g_bindings = false;

void changeControls(int index, int turn)
{
    if (index == kKeyBindingsRow)
        openBindings(true);
    else
        M_ChangeControlRow(index, turn);
}

// GAME: a level to start a new game at (not in a network game nor a demo),
// the cheats (in a level played alone), the launcher's (ui/m_game_rows),
// ending it. LEVEL and CHEATS open a popup (V_Popup): the level's skill, the
// cheats to have; nothing changes until it is confirmed. What changes them
// is the game's (g_game).
enum class GameRow
{
    Level,
    Cheats,
    AutoSave, // this game's own (game/g_autosave), not in a network game
    Record,   // RECORD DEMO / STOP RECORDING (game/g_demo), in a level played alone
    Shared,   // the first of ui/m_game_rows'
    End = Shared + 100,
};
std::size_t g_level = 0; // the LEVEL chosen, of G_Levels()
int g_skill = sk_medium;
bool g_hardcore = false; // the LEVEL popup's HARDCORE

// The popup open, its row chosen, and what it holds until confirmed: the
// skill; the cheats (StartCheat's bits; kStartArsenal: given).
enum class Popup
{
    None,
    Level,
    Cheats
};
Popup g_popup = Popup::None;
// Something changed since the page opened: saved as it closes.
bool g_changed = false;
int g_popupRow = 0;
int g_popupCheats = 0;
constexpr const char* kSkills[] = {"I'M TOO YOUNG TO DIE", "HEY, NOT TOO ROUGH", "HURT ME PLENTY",
                                   "ULTRA-VIOLENCE", "NIGHTMARE!"};
constexpr int kCheatRows[] = {kStartGod, kStartArsenal, kStartAmmo, kStartNoclip};

GameLevel levelChosen()
{
    const std::vector<GameLevel> levels = G_Levels();
    return levels[std::min(g_level, levels.size() - 1)];
}

std::vector<GameRow> gameRowsNow()
{
    std::vector<GameRow> rows;
    if (G_CanChooseLevel() && !G_Levels().empty())
        rows.push_back(GameRow::Level);
    if (G_CheatsAllowed())
        rows.push_back(GameRow::Cheats);
    if (!G_Session().netgame)
        rows.push_back(GameRow::AutoSave);
    if (G_DemoRecording() || (!G_Session().netgame && !G_DemoPlayback() && !G_Hardcore() &&
                              G_Session().gamestate == GS_LEVEL))
        rows.push_back(GameRow::Record);
    for (std::size_t i = 0; i < M_DescribeGameRows().size(); ++i)
        rows.push_back(
            static_cast<GameRow>(static_cast<int>(GameRow::Shared) + static_cast<int>(i)));
    rows.push_back(GameRow::End);
    return rows;
}

std::vector<SettingRow> gameRows()
{
    const std::vector<SettingRow> shared = M_DescribeGameRows();
    std::vector<SettingRow> rows;
    for (const GameRow row : gameRowsNow()) {
        switch (row) {
        case GameRow::Level: {
            const GameLevel level = levelChosen();
            SettingRow r{"LEVEL", G_MapName(level.episode, level.map),
                         "A NEW GAME THERE: ITS SKILL NEXT"};
            r.action = "CHOOSE";
            rows.push_back(r);
            break;
        }
        case GameRow::Cheats: {
            SettingRow r{"CHEATS", "", "GOD MODE, ALL WEAPONS, INFINITE AMMO, NO CLIPPING"};
            r.action = "OPEN";
            rows.push_back(r);
            break;
        }
        case GameRow::AutoSave:
            rows.push_back({"AUTO SAVE", G_AutoSaveOn() ? "ON" : "OFF",
                            "SAVES AS A LEVEL ENDS AND WHEN YOU QUIT"});
            break;
        case GameRow::Record: {
            SettingRow r = G_DemoRecording()
                               ? SettingRow{"STOP RECORDING", "", "THE DEMO KEPT: INFO, DEMOS"}
                               : SettingRow{"RECORD DEMO", "", "THIS LEVEL AGAIN FROM ITS START"};
            r.action = G_DemoRecording() ? "STOP" : "RECORD";
            rows.push_back(r);
            break;
        }
        case GameRow::End: {
            SettingRow end{"END GAME", "",
                           G_Session().usergame ? "BACK TO THE TITLE SCREEN"
                                                : "NO GAME IS BEING PLAYED"};
            end.action = "END";
            rows.push_back(end);
            break;
        }
        default:
            rows.push_back(shared[static_cast<std::size_t>(static_cast<int>(row) -
                                                           static_cast<int>(GameRow::Shared))]);
        }
    }
    return rows;
}

// (turn 0: its action, the confirm button.)
void changeGame(int index, int turn)
{
    const GameRow row = gameRowsNow()[static_cast<std::size_t>(index)];
    const int count = static_cast<int>(G_Levels().size());
    switch (row) {
    case GameRow::Level:
        if (turn == 0) {
            g_popup = Popup::Level;
            g_popupRow = 0;
        } else
            g_level = static_cast<std::size_t>((static_cast<int>(g_level) + turn + count) % count);
        return;
    case GameRow::Cheats:
        g_popup = Popup::Cheats;
        g_popupRow = 0;
        g_popupCheats = G_CheatsOn();
        return;
    case GameRow::AutoSave:
        G_ChooseAutoSave(!G_AutoSaveOn());
        return;
    case GameRow::Record:
        if (turn != 0)
            return; // (its action, the confirm button)
        if (G_DemoRecording())
            G_StopRecording();
        else if (G_RecordThisLevel())
            M_LeaveMenus();
        return;
    case GameRow::End:
        M_EndGame();
        return;
    default: {
        const int shared = static_cast<int>(row) - static_cast<int>(GameRow::Shared);
        if (shared == kMessagesRow)
            M_ToggleMessages();
        else
            M_ChangeGameRow(shared, turn);
    }
    }
}

V_Popup popupShown()
{
    V_Popup popup;
    popup.chosen = g_popupRow;
    if (g_popup == Popup::Level) {
        const GameLevel level = levelChosen();
        popup.title = HU_LevelTitle(level.episode, level.map);
        popup.about = g_hardcore && g_popupRow == 1 ? "ONE SAVE, THE GAME'S OWN: GONE IF YOU DIE"
                                                    : "A NEW GAME THERE: THIS GAME ENDS";
        popup.rows = {{"SKILL", kSkills[std::clamp(g_skill, 0, 4)], ""},
                      {"HARDCORE", g_hardcore ? "ON" : "OFF", ""}};
        popup.hints = {{V_ConfirmButton(), "START"}, {V_BackButton(), "CANCEL"}};
    } else {
        popup.title = "CHEATS";
        popup.about = "USED: THIS GAME'S LEVELS NO LONGER COUNT";
        static const char* const kNames[] = {"GOD MODE", "ALL WEAPONS", "INFINITE AMMO",
                                             "NO CLIPPING"};
        for (std::size_t i = 0; i < std::size(kCheatRows); ++i)
            popup.rows.push_back({kNames[i], g_popupCheats & kCheatRows[i] ? "ON" : "OFF", ""});
        popup.hints = {{V_ConfirmButton(), "APPLY"}, {V_BackButton(), "CANCEL"}};
    }
    return popup;
}

// The popup's keys: up and down its rows, left and right their values,
// confirm, back (or Start: m_menu's) cancels.
void popupKey(int key)
{
    const int count = static_cast<int>(popupShown().rows.size());
    switch (key) {
    case KEY_UPARROW:
    case KEY_DOWNARROW: {
        const int before = g_popupRow;
        g_popupRow = std::clamp(g_popupRow + (key == KEY_DOWNARROW ? 1 : -1), 0, count - 1);
        if (g_popupRow != before)
            S_StartSound(nullptr, sfx_pstop);
        return;
    }
    case KEY_LEFTARROW:
    case KEY_RIGHTARROW:
        if (g_popup == Popup::Level && g_popupRow == 1)
            g_hardcore = !g_hardcore;
        else if (g_popup == Popup::Level)
            g_skill = std::clamp(g_skill + (key == KEY_RIGHTARROW ? 1 : -1), 0, 4);
        else
            g_popupCheats ^= kCheatRows[std::clamp(g_popupRow, 0, count - 1)];
        S_StartSound(nullptr, sfx_stnmov);
        return;
    case KEY_ENTER: {
        const Popup open = g_popup;
        g_popup = Popup::None;
        g_changed = true;
        S_StartSound(nullptr, sfx_pistol);
        if (open == Popup::Level) {
            G_ChooseHardcore(g_hardcore);
            G_StartAtLevel(static_cast<skill_t>(g_skill), levelChosen());
            M_LeaveMenus();
            return;
        }
        // Each one changed: switched; ALL WEAPONS on: given.
        const int now = G_CheatsOn();
        for (const int cheat : kCheatRows) {
            const bool wanted = (g_popupCheats & cheat) != 0;
            if (cheat == kStartArsenal ? wanted : wanted != ((now & cheat) != 0))
                G_SetCheat(cheat, wanted);
        }
        return;
    }
    case KEY_BACKSPACE:
        g_popup = Popup::None;
        S_StartSound(nullptr, sfx_swtchn);
        return;
    default:
        return;
    }
}

constexpr SettingsTab kTabs[] = {
    {"GAME", gameRows, changeGame},
    {"GRAPHICS", graphicsRows, changeGraphics},
    {"SOUND", soundRows, changeSound},
    {"CONTROLS", M_DescribeControlRows, changeControls},
    {"LAYOUT", M_DescribeLayoutRows, changeLayout},
};
constexpr SettingsTab kBindingsPage = {"KEY BINDINGS", M_DescribeBindingRows, M_ChangeBindingRow};
int g_tab = 0;
int g_row = 0; // the row chosen, in the tab shown
// HIDE: the page away, the game as it looks with what was chosen, until a
// button brings the page back.
bool g_hidden = false;

// The tab shown, or KEY BINDINGS.
const SettingsTab& shown()
{
    return g_bindings ? kBindingsPage : kTabs[g_tab];
}

void openBindings(bool open)
{
    g_bindings = open;
    g_row = open ? 0 : kKeyBindingsRow;
}

// The letters' colours, made from the game's palette when first drawn.
V_Tints g_tints;
bool g_tintsMade = false;

PER_GAME(g_changed, g_popup, g_popupRow, g_popupCheats, g_level, g_skill, g_hardcore, g_bindings,
         g_tab, g_row, g_hidden, g_gamesFont, g_otherFonts, g_tints, g_tintsMade);

const byte* playpal()
{
    return W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
}

// The small font's picture of c, or null if it has none.
patch_t* glyph(char c)
{
    const int index = std::toupper(static_cast<unsigned char>(c)) - HU_FONTSTART;
    return index >= 0 && index < HU_FONTSIZE ? HU_FontChar(index) : nullptr;
}

int textWidth(const std::string& text)
{
    int width = 0;
    for (const char c : text) {
        if (V_IsButtonChar(c))
            width += V_ButtonAdvance(c);
        else if (const patch_t* letter = glyph(c))
            width += SHORT(letter->width);
        else
            width += 4;
    }
    return width;
}

// Text in the small font, its top-left at (x, y) in the frame's pixels (all
// its width, in widescreen), cut at the right edge.
void drawText(int x, int y, const std::string& text, V_Tone tone)
{
    const byte* const tint = tone == V_Tone::White  ? g_tints.white
                             : tone == V_Tone::Gold ? g_tints.gold
                             : tone == V_Tone::Grey ? g_tints.grey
                                                    : nullptr;
    // The letters through the tint, then what patches are drawn through
    // anyway (the hardware's view behind: its index kept out of them).
    const byte* const remap = V_PatchRemap();
    byte tinted[256];
    for (int i = 0; i < 256; ++i)
        tinted[i] = remap[tint ? tint[i] : i];
    for (const char c : text) {
        if (V_IsButtonChar(c)) {
            V_DrawButton(x, y, c, playpal());
            x += V_ButtonAdvance(c);
            continue;
        }
        patch_t* const letter = glyph(c);
        if (!letter) {
            x += 4;
            continue;
        }
        if (x + SHORT(letter->width) > SCREENWIDTH)
            return;
        V_SetPatchRemap(tinted);
        V_DrawPatch(x - WIDESCREENDELTA, y - TALLSCREENDELTA, 0, letter);
        V_SetPatchRemap(remap);
        x += SHORT(letter->width);
    }
}

} // namespace

void M_OpenSettingsPage()
{
    g_tab = 0;
    g_row = 0;
    g_bindings = false;
    g_hidden = false;
    g_popup = Popup::None;
    // LEVEL: the one played (the first: none), at its skill.
    const std::vector<GameLevel> levels = G_Levels();
    g_level = 0;
    for (std::size_t i = 0; i < levels.size(); ++i)
        if (levels[i].episode == G_Session().gameepisode && levels[i].map == G_Session().gamemap)
            g_level = i;
    g_skill = G_Session().usergame ? G_Session().gameskill : sk_medium;
    if (g_gamesFont.empty())
        g_gamesFont = M_SoundFontFile();
    const std::vector<std::string> fonts = I_SoundFonts();
    g_otherFonts = std::any_of(fonts.begin(), fonts.end(), [](const std::string& font) {
        return font != g_gamesFont && !I_IsBuiltinSoundFont(font);
    });
}

bool M_SettingsPageKey(int key)
{
    if (g_popup != Popup::None && !g_hidden) {
        popupKey(key);
        return true;
    }
    if (g_hidden || key == KEY_MENUNORTH) {
        g_hidden = !g_hidden;
        S_StartSound(nullptr, g_hidden ? sfx_swtchx : sfx_swtchn);
        return true;
    }
    if (key == KEY_BACKSPACE) {
        if (!g_bindings)
            return false;
        openBindings(false);
        S_StartSound(nullptr, sfx_swtchn);
        return true;
    }
    if (key == KEY_TABPREV || key == KEY_TABNEXT) {
        if (g_bindings)
            return true;
        g_tab = V_TurnTab(g_tab, key == KEY_TABNEXT ? 1 : -1, static_cast<int>(std::size(kTabs)));
        g_row = 0;
        S_StartSound(nullptr, sfx_pstop);
        return true;
    }
    const std::vector<SettingRow> rows = shown().rows();
    const int count = static_cast<int>(rows.size());
    const int before = g_row;
    switch (key) {
    case KEY_UPARROW:
    case KEY_DOWNARROW:
        g_row = std::clamp(g_row + (key == KEY_DOWNARROW ? 1 : -1), 0, count - 1);
        if (g_row != before)
            S_StartSound(nullptr, sfx_pstop);
        break;
    case KEY_LEFTARROW:
    case KEY_RIGHTARROW:
    case KEY_ENTER:
        // (Something to do: by the confirm button alone, turn 0; a value it
        // has, left and right change.)
        if (!rows[static_cast<std::size_t>(g_row)].action.empty()) {
            if (key == KEY_ENTER) {
                S_StartSound(nullptr, sfx_pistol);
                shown().change(g_row, 0);
            } else if (!rows[static_cast<std::size_t>(g_row)].value.empty()) {
                g_changed = true;
                shown().change(g_row, key == KEY_LEFTARROW ? -1 : 1);
                S_StartSound(nullptr, sfx_stnmov);
            }
            break;
        }
        if (rows[static_cast<std::size_t>(g_row)].fixed)
            break;
        g_changed = true;
        shown().change(g_row, key == KEY_LEFTARROW ? -1 : 1);
        S_StartSound(nullptr, sfx_stnmov); // (at the volume just chosen)
        break;
    default:
        break;
    }
    return true;
}

void M_SettingsPageClosed()
{
    if (!g_changed)
        return;
    g_changed = false;
    M_SaveDefaults();
}

bool M_SettingsPageHidden()
{
    return g_hidden;
}

const char* M_SettingsPageItem()
{
    if (g_hidden)
        return "HIDDEN";
    static std::string name;
    if (g_popup != Popup::None) {
        const V_Popup popup = popupShown();
        name = popup.rows[static_cast<std::size_t>(g_popupRow)].name;
        return name.c_str();
    }
    name = shown().rows()[static_cast<std::size_t>(g_row)].name;
    if (V_IsButtonChar(name[0])) // (a button's picture and a space)
        name.erase(0, 2);
    return name.c_str();
}

void M_DrawSettingsPage(bool melting)
{
    if (g_hidden)
        return;
    if (!g_tintsMade) {
        V_MakeTints(playpal(), g_tints);
        g_tintsMade = true;
    }
    R_DimFrame(melting);

    std::vector<std::string> titles;
    if (g_bindings)
        titles.emplace_back(kBindingsPage.title);
    else
        for (const SettingsTab& tab : kTabs)
            titles.emplace_back(tab.title);
    const V_Font font{playpal(), textWidth, drawText};
    const int top = V_DrawTopTabs(titles, g_bindings ? 0 : g_tab, font, true);

    const std::vector<SettingRow> rows = shown().rows();
    V_DrawSettingRows(rows, g_row, top, font);
    const SettingRow& chosen = rows[static_cast<std::size_t>(g_row)];
    std::vector<V_Hint> hints{{PadGlyph::Triangle, "HIDE"}, {V_BackButton(), "BACK"}};
    if (!chosen.action.empty())
        hints.push_back({V_ConfirmButton(), chosen.action});
    V_DrawFooter({chosen.note, V_Tone::Grey, hints}, font);
    if (g_popup != Popup::None)
        V_DrawPopup(popupShown(), font);
}

} // namespace engine
