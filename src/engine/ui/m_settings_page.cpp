// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_settings_page.h"

#include "core/doomdef.h"
#include "core/m_swap.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_tabs.h"
#include "render/v_video.h"
#include "ui/hu_stuff.h"
#include "wad/w_wad.h"

#include <cctype>
#include <iterator>
#include <string>
#include <vector>

namespace engine {

namespace {

// The page's tabs: a title, and what draws the tab from `top` down (null:
// nothing yet). To add one is to add its line. (Placeholders, until the
// settings move here.)
struct SettingsTab
{
    const char* title;
    void (*draw)(int top);
};
constexpr SettingsTab kTabs[] = {
    {"TAB 1", nullptr},
    {"TAB 2", nullptr},
    {"TAB 3", nullptr},
    {"TAB 4", nullptr},
};
int g_tab = 0;

// The letters' colours, made from the game's palette when first drawn.
V_Tints g_tints;
bool g_tintsMade = false;

PER_GAME(g_tab, g_tints, g_tintsMade);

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

// Text in the small font and a colour of V_Tints, its top-left at (x, y) in
// the frame's pixels (all its width, in widescreen), cut at the right edge.
void drawText(int x, int y, const std::string& text, const byte* tint)
{
    // The letters through the tint, then what patches are drawn through
    // anyway (the hardware's view behind: its index kept out of them).
    const byte* const remap = V_PatchRemap();
    byte tinted[256];
    for (int i = 0; i < 256; ++i)
        tinted[i] = remap[tint[i]];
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
}

void M_SwitchSettingsTab(int direction)
{
    g_tab = V_TurnTab(g_tab, direction, static_cast<int>(std::size(kTabs)));
}

const char* M_SettingsTabTitle()
{
    return kTabs[g_tab].title;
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
    if (const auto draw = kTabs[g_tab].draw)
        draw(top);

    for (const V_PlacedHint& hint : V_PlaceHints(
             {{V_BackButton(), "BACK"}, {PadGlyph::Start, "CLOSE"}}, "", SCREENWIDTH, textWidth))
        drawText(hint.x, kHintLineY, hint.text, g_tints.grey);
}

} // namespace engine
