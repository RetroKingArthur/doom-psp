// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_settings_page.h"

#include "core/doomdef.h"
#include "core/m_swap.h"
#include "core/per_game.h"
#include "core/sounds.h"
#include "core/z_zone.h"
#include "game/m_settings.h"
#include "game/m_sound_rows.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_tabs.h"
#include "render/v_video.h"
#include "sound/s_sound.h"
#include "sys/i_sound.h"
#include "ui/hu_stuff.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <vector>

namespace engine {

namespace {

// A tab: its title, and its rows from the top, each with its value, and what
// changes one (turn: -1 or 1). To add one is to fill one in and add it to
// kTabs.
struct SettingsTab
{
    const char* title;
    std::vector<SettingRow> (*rows)() = nullptr; // (null: nothing yet)
    void (*change)(int row, int turn) = nullptr;
};

// SOUND: the launcher's (game/m_sound_rows). A .sf2 file is read into memory
// the game has taken: only the one it began with is offered here (its room
// is free again when another plays), the others in the launcher.
std::string g_gamesFont;
bool g_otherFonts = false;

std::vector<SettingRow> soundRows()
{
    std::vector<SettingRow> rows;
    for (const SoundRow row : M_SoundRows()) {
        rows.push_back(M_DescribeSoundRow(row));
        if (row == SoundRow::Music && g_otherFonts && M_Settings().snd_music &&
            I_SoundFontProblem().empty())
            rows.back().note = "OTHER SOUNDFONTS: IN THE LAUNCHER";
    }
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

// (The others placeholders, until their settings move here.)
constexpr SettingsTab kTabs[] = {
    {"SOUND", soundRows, changeSound},
    {"TAB 2"},
    {"TAB 3"},
    {"TAB 4"},
};
int g_tab = 0;
int g_row = 0; // the row chosen, in the tab shown

std::vector<SettingRow> rowsShown()
{
    const auto rows = kTabs[g_tab].rows;
    return rows ? rows() : std::vector<SettingRow>{};
}

// The letters' colours, made from the game's palette when first drawn.
V_Tints g_tints;
bool g_tintsMade = false;

PER_GAME(g_tab, g_row, g_gamesFont, g_otherFonts, g_tints, g_tintsMade);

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

// Cut to fit `width` pixels, with "..." when shortened.
std::string fitted(std::string text, int width)
{
    if (textWidth(text) <= width)
        return text;
    while (!text.empty() && textWidth(text + "...") > width)
        text.pop_back();
    return text + "...";
}

// Text in the small font and a colour of V_Tints (null: its own), its top-left at (x, y) in
// the frame's pixels (all its width, in widescreen), cut at the right edge.
void drawText(int x, int y, const std::string& text, const byte* tint)
{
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
        V_DrawPatch(x - WIDESCREENDELTA, y, 0, letter);
        V_SetPatchRemap(remap);
        x += SHORT(letter->width);
    }
}

} // namespace

void M_OpenSettingsPage()
{
    g_tab = 0;
    g_row = 0;
    if (g_gamesFont.empty())
        g_gamesFont = M_SoundFontFile();
    const std::vector<std::string> fonts = I_SoundFonts();
    g_otherFonts = std::any_of(fonts.begin(), fonts.end(), [](const std::string& font) {
        return font != g_gamesFont && !I_IsBuiltinSoundFont(font);
    });
}

void M_SettingsPageKey(int key)
{
    if (key == KEY_TABPREV || key == KEY_TABNEXT) {
        g_tab = V_TurnTab(g_tab, key == KEY_TABNEXT ? 1 : -1, static_cast<int>(std::size(kTabs)));
        g_row = 0;
        S_StartSound(nullptr, sfx_pstop);
        return;
    }
    const int count = static_cast<int>(rowsShown().size());
    if (!count)
        return;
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
        kTabs[g_tab].change(g_row, key == KEY_LEFTARROW ? -1 : 1);
        S_StartSound(nullptr, sfx_stnmov); // (at the volume just chosen)
        break;
    default:
        break;
    }
}

const char* M_SettingsPageItem()
{
    static std::string name;
    const std::vector<SettingRow> rows = rowsShown();
    name = rows.empty() ? kTabs[g_tab].title : rows[static_cast<std::size_t>(g_row)].name;
    return name.c_str();
}

void M_DrawSettingsPage(bool melting)
{
    if (!g_tintsMade) {
        V_MakeTints(playpal(), g_tints);
        g_tintsMade = true;
    }
    R_DimFrame(melting);

    std::vector<std::string> titles;
    titles.reserve(std::size(kTabs));
    for (const SettingsTab& tab : kTabs)
        titles.emplace_back(tab.title);
    const int top =
        V_DrawTopTabs(titles, g_tab,
                      {playpal(), textWidth,
                       [](int x, int y, const std::string& title, bool current) {
                           drawText(x, y, title, current ? g_tints.white : g_tints.grey);
                       }},
                      true);

    // The rows as the launcher's: the one chosen white, its values at the
    // right; what it is, at the bottom.
    constexpr int kTitle = kHintEdge + 20, kRowHeight = 10, kSetIn = 10;
    const std::vector<SettingRow> rows = rowsShown();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const SettingRow& row = rows[static_cast<std::size_t>(i)];
        const bool chosen = i == g_row;
        const int y = top + i * kRowHeight;
        const int x = kTitle + (row.sub ? kSetIn : 0);
        if (chosen)
            drawText(x - 10, y, ">", g_tints.white);
        drawText(x, y, row.name, chosen ? g_tints.white : nullptr);
        const int right = SCREENWIDTH - kHintEdge;
        const std::string value =
            fitted("< " + row.value + " >", right - x - textWidth(row.name) - 12);
        drawText(right - textWidth(value), y, value, chosen ? g_tints.white : g_tints.grey);
    }
    if (!rows.empty())
        drawText(kHintEdge, kHintNoteY,
                 fitted(rows[static_cast<std::size_t>(g_row)].note, SCREENWIDTH - 2 * kHintEdge),
                 g_tints.grey);

    for (const V_PlacedHint& hint :
         V_PlaceHints({{PadGlyph::LeftRight, rows.empty() ? "" : "CHANGE"},
                       {V_BackButton(), "BACK"},
                       {PadGlyph::Start, "CLOSE"}},
                      "", SCREENWIDTH, textWidth))
        drawText(hint.x, kHintLineY, hint.text, g_tints.grey);
}

} // namespace engine
