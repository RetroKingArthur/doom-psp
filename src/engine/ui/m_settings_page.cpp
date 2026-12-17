// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_settings_page.h"

#include "core/doomdef.h"
#include "core/m_swap.h"
#include "core/per_game.h"
#include "core/sounds.h"
#include "core/z_zone.h"
#include "game/g_session.h"
#include "game/m_control_rows.h"
#include "game/m_graphics_rows.h"
#include "game/m_layout_rows.h"
#include "game/m_settings.h"
#include "game/m_sound_rows.h"
#include "render/r_main.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_footer.h"
#include "render/v_font.h"
#include "render/v_tabs.h"
#include "render/v_video.h"
#include "sound/s_sound.h"
#include "sys/i_sound.h"
#include "sys/i_video.h"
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

void applyViewSize()
{
    R_SetViewSize(M_Settings().screenblocks, M_Settings().detailLevel);
}

// GRAPHICS: the launcher's (game/m_graphics_rows), seen at once; then, with
// the launcher's DEBUG OPTIONS, the hardware renderer's test mode.
constexpr const char* kHwTests[] = {"OFF",     "FINE FLOORS", "PLAIN FLOORS", "NO OCCLUSION",
                                    "NO DRAW", "NO SKY MASK", "GE AFTER",     "PROFILE"};
constexpr int kHwTestCount = static_cast<int>(std::size(kHwTests));

std::vector<SettingRow> graphicsRows()
{
    std::vector<SettingRow> rows;
    for (const GraphicsRow row : M_GraphicsRows())
        rows.push_back(M_DescribeGraphicsRow(row));
    if (M_Settings().debug_options)
        rows.push_back({"HW TEST",
                        kHwTests[std::clamp(M_Settings().video_hw_test, 0, kHwTestCount - 1)],
                        "TO FIND THE HARDWARE RENDERER'S PROBLEMS"});
    return rows;
}

void changeGraphics(int index, int turn)
{
    const std::vector<GraphicsRow> rows = M_GraphicsRows();
    if (index == static_cast<int>(rows.size())) {
        int& test = M_EditSettings().video_hw_test;
        test = (test + turn + kHwTestCount) % kHwTestCount;
        return;
    }
    M_ChangeGraphicsRow(rows[static_cast<std::size_t>(index)], turn);
    I_ApplyVideoOptions();
    applyViewSize(); // (DETAIL)
}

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

std::vector<SettingRow> layoutRows()
{
    std::vector<SettingRow> rows;
    for (const LayoutRow row : M_LayoutRows())
        rows.push_back(M_DescribeLayoutRow(row));
    return rows;
}

void changeLayout(int index, int turn)
{
    M_ChangeLayoutRow(M_LayoutRows()[static_cast<std::size_t>(index)], turn);
    applyViewSize();
}

// GAME: the messages, and ending it.
std::vector<SettingRow> gameRows()
{
    SettingRow end{"END GAME", "",
                   G_Session().usergame ? "BACK TO THE TITLE SCREEN" : "NO GAME IS BEING PLAYED"};
    end.action = "END";
    return {
        {"MESSAGES", M_Settings().showMessages ? "ON" : "OFF", "WHAT YOU PICK UP, AT THE TOP LEFT"},
        end};
}

void changeGame(int index, int /*turn*/)
{
    if (index == 0)
        M_ToggleMessages();
    else
        M_EndGame();
}

constexpr SettingsTab kTabs[] = {
    {"GRAPHICS", graphicsRows, changeGraphics},
    {"SOUND", soundRows, changeSound},
    {"CONTROLS", M_DescribeControlRows, M_ChangeControlRow},
    {"LAYOUT", layoutRows, changeLayout},
    {"GAME", gameRows, changeGame},
};
int g_tab = 0;
int g_row = 0; // the row chosen, in the tab shown
// HIDE: the page away, the game as it looks with what was chosen, until a
// button brings the page back.
bool g_hidden = false;

std::vector<SettingRow> rowsShown()
{
    return kTabs[g_tab].rows();
}

// The letters' colours, made from the game's palette when first drawn.
V_Tints g_tints;
bool g_tintsMade = false;

PER_GAME(g_tab, g_row, g_hidden, g_gamesFont, g_otherFonts, g_tints, g_tintsMade);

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
        V_DrawPatch(x - WIDESCREENDELTA, y, 0, letter);
        V_SetPatchRemap(remap);
        x += SHORT(letter->width);
    }
}

// At the right edge: where the `visible` rows from `first` are among `count`.
void drawScrollBar(int top, int height, int first, int visible, int count)
{
    constexpr int kWidth = 2;
    const byte* const remap = V_PatchRemap();
    const auto colour = [remap](int grey) {
        return remap[static_cast<byte>(V_NearestColour(playpal(), grey, grey, grey))];
    };
    const byte track = colour(48), shown = colour(160);
    const int from = height * first / count, to = height * (first + visible) / count;
    for (int y = 0; y < height; ++y)
        std::fill_n(screens[0] + (top + y) * SCREENWIDTH + SCREENWIDTH - kHintEdge / 2 - 1, kWidth,
                    y >= from && y < to ? shown : track);
}

} // namespace

void M_OpenSettingsPage()
{
    g_tab = 0;
    g_row = 0;
    g_hidden = false;
    if (g_gamesFont.empty())
        g_gamesFont = M_SoundFontFile();
    const std::vector<std::string> fonts = I_SoundFonts();
    g_otherFonts = std::any_of(fonts.begin(), fonts.end(), [](const std::string& font) {
        return font != g_gamesFont && !I_IsBuiltinSoundFont(font);
    });
}

bool M_SettingsPageKey(int key)
{
    if (g_hidden || key == KEY_MENUNORTH) {
        g_hidden = !g_hidden;
        S_StartSound(nullptr, g_hidden ? sfx_swtchx : sfx_swtchn);
        return true;
    }
    if (key == KEY_BACKSPACE)
        return false;
    if (key == KEY_TABPREV || key == KEY_TABNEXT) {
        g_tab = V_TurnTab(g_tab, key == KEY_TABNEXT ? 1 : -1, static_cast<int>(std::size(kTabs)));
        g_row = 0;
        S_StartSound(nullptr, sfx_pstop);
        return true;
    }
    const std::vector<SettingRow> rows = rowsShown();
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
        // (Something to do: by the confirm button alone.)
        if (!rows[static_cast<std::size_t>(g_row)].action.empty()) {
            if (key == KEY_ENTER) {
                S_StartSound(nullptr, sfx_pistol);
                kTabs[g_tab].change(g_row, 1);
            }
            break;
        }
        if (rows[static_cast<std::size_t>(g_row)].fixed)
            break;
        kTabs[g_tab].change(g_row, key == KEY_LEFTARROW ? -1 : 1);
        S_StartSound(nullptr, sfx_stnmov); // (at the volume just chosen)
        break;
    default:
        break;
    }
    return true;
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
    name = rowsShown()[static_cast<std::size_t>(g_row)].name;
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
    titles.reserve(std::size(kTabs));
    for (const SettingsTab& tab : kTabs)
        titles.emplace_back(tab.title);
    const V_Font font{playpal(), textWidth, drawText};
    const int top = V_DrawTopTabs(titles, g_tab, font, true);

    // The rows as the launcher's: the one chosen white, its values at the
    // right; what it is, at the bottom.
    constexpr int kTitle = kHintEdge + 20, kRowHeight = 10, kSetIn = 10;
    const std::vector<SettingRow> rows = rowsShown();
    // More than fit: scrolled to the one chosen and the next.
    const int count = static_cast<int>(rows.size());
    const int visible = std::min(count, (kHintNoteY - top) / kRowHeight);
    const int first = std::clamp(g_row - visible + 2, 0, count - visible);
    if (visible < count)
        drawScrollBar(top, visible * kRowHeight, first, visible, count);
    for (int i = first; i < first + visible; ++i) {
        const SettingRow& row = rows[static_cast<std::size_t>(i)];
        const bool chosen = i == g_row;
        const int y = top + (i - first) * kRowHeight;
        const int x = kTitle + (row.sub ? kSetIn : 0);
        if (chosen)
            drawText(x - 10, y, ">", V_Tone::White);
        drawText(x, y, row.name, chosen ? V_Tone::White : V_Tone::Warn);
        if (!row.action.empty())
            continue;
        const int right = SCREENWIDTH - kHintEdge;
        const std::string value = V_FitText(font, row.fixed ? row.value : "< " + row.value + " >",
                                            right - x - textWidth(row.name) - 12);
        drawText(right - textWidth(value), y, value, chosen ? V_Tone::White : V_Tone::Grey);
    }
    const SettingRow& chosen = rows[static_cast<std::size_t>(g_row)];
    std::vector<V_Hint> hints{{PadGlyph::Triangle, "HIDE"}, {V_BackButton(), "BACK"}};
    if (!chosen.action.empty())
        hints.push_back({V_ConfirmButton(), chosen.action});
    V_DrawFooter({chosen.note, V_Tone::Grey, hints}, font);
}

} // namespace engine
