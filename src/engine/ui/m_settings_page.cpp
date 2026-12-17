// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_settings_page.h"

#include "core/doomdef.h"
#include "core/m_swap.h"
#include "core/per_game.h"
#include "core/z_zone.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_video.h"
#include "ui/hu_stuff.h"
#include "wad/w_wad.h"

#include <cctype>
#include <string>
#include <vector>

namespace engine {

namespace {

// (Placeholders, until the settings move here.)
const std::vector<std::string> kTabs = {"TAB 1", "TAB 2", "TAB 3", "TAB 4"};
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
    const int count = static_cast<int>(kTabs.size());
    g_tab = (g_tab + direction + count) % count;
}

const char* M_SettingsTabTitle()
{
    return kTabs[static_cast<std::size_t>(g_tab)].c_str();
}

void M_DrawSettingsPage(bool melting)
{
    if (!g_tintsMade) {
        V_MakeTints(playpal(), g_tints);
        g_tintsMade = true;
    }
    R_DimFrame(melting);

    const std::string heading = "SETTINGS";
    drawText((SCREENWIDTH - textWidth(heading)) / 2, kHeadingY, heading, g_tints.gold);
    V_DrawTabBar(kTabs, g_tab, playpal(), textWidth,
                 [](int x, const std::string& title, bool shown) {
                     drawText(x, kTabRowY, title, shown ? g_tints.white : g_tints.grey);
                 });
    for (const V_PlacedHint& hint : V_PlaceHints(
             {{V_BackButton(), "BACK"}, {PadGlyph::Start, "CLOSE"}}, "", SCREENWIDTH, textWidth))
        drawText(hint.x, kHintLineY, hint.text, g_tints.grey);
}

} // namespace engine
