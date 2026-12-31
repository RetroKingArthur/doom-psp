// SPDX-License-Identifier: GPL-2.0-or-later
//
// The PSP's buttons as small pictures, for text that tells the player what
// to press: the launcher's hints, the game's prompts. Each button has a
// character (below the printable ones), so a string can name a button
// among its words; the text writers (M_WriteText, the launcher's drawText)
// draw it with V_DrawButton.
//
#pragma once

#include "core/doomdef.h"
#include "core/doomtype.h"
#include "render/v_ui.h"

#include <functional>
#include <string>
#include <vector>

namespace engine {

// In platform::PadButton's order (the launcher's key binding rows).
enum class PadGlyph : unsigned char
{
    Up = 0x10,
    Down,
    Left,
    Right,
    Cross,
    Circle,
    Square,
    Triangle,
    L,
    R,
    Start,
    Select,
    LeftRight, // the d-pad's left and right: change a value
    UpDown,    // its up and down: choose
};

// The character naming a button in text.
constexpr char V_ButtonChar(PadGlyph g)
{
    return static_cast<char>(g);
}

// Whether c names a button.
constexpr bool V_IsButtonChar(char c)
{
    return c >= static_cast<char>(PadGlyph::Up) && c <= static_cast<char>(PadGlyph::UpDown);
}

// The button for the pad button with this index (platform::PadButton's bit).
PadGlyph V_PadButtonGlyph(int index);

// The buttons that confirm and go back, as the system assigns them (Cross
// and Circle, or the other way round on Japanese consoles).
PadGlyph V_ConfirmButton();
PadGlyph V_BackButton();

// A hint line's place for the button c: the d-pad first, then the face
// buttons, Cross, Square, Triangle, Circle, then the rest (L, R, START,
// SELECT). The same on every screen.
int V_HintRank(char c);
// A hint line ("X DETAILS  O BACK  ^ SEARCH": each a button and its words)
// in that order, the same gaps between them; text before the first button
// leaves it as it is.
std::string V_OrderHints(const std::string& hints);

// A screen's bottom line, the same on every screen: the buttons and what
// each does there ("": left out, the others close up). From the left in
// V_HintRank's order; START and SELECT at the right, or `instead` (what
// stops it, shown in place of START); kHintEdge from both sides, closer
// together when the line is full.
struct V_Hint
{
    PadGlyph button;
    std::string action;
    // Another word it can show (MARK / CLEAR): room is kept for the wider,
    // so the others stay put as it changes.
    std::string other = {};
    // Shown, but greyed out: nothing for it to do yet (INFO with no game
    // chosen).
    bool off = false;
};
// (Every screen's margins, left and right: the tabs' L and R too, and the
// game list.)
constexpr int kHintEdge = 10;
// Its two lines' tops on a 200-high screen: the note, the buttons.
constexpr int kHintNoteY = 174;
constexpr int kHintLineY = 186;
// Theirs in the frame now: at its bottom in a taller one (NATIVE's; the
// UI's room, in its units: render/v_ui).
// (The launcher's: in the middle of its frame's bottom band, render/v_tabs.)
int V_UiHintNoteY();
inline int V_HintNoteY()
{
    return V_UiActive() ? V_UiHintNoteY() : kHintNoteY + V_UiHeight() - ORIGHEIGHT;
}
inline int V_HintLineY()
{
    return V_HintNoteY() + (kHintLineY - kHintNoteY);
}
// Where each goes, `width` wide (measure: a text's width in the screen's
// font); room: how wide it may be drawn (the caller's font fits it).
struct V_PlacedHint
{
    int x;
    int room;
    std::string text;
    bool instead;     // (`instead`'s, drawn in gold)
    bool off = false; // (greyed out: V_Hint's off)
};
std::vector<V_PlacedHint> V_PlaceHints(const std::vector<V_Hint>& hints, const std::string& instead,
                                       int width,
                                       const std::function<int(const std::string&)>& measure);

// The index of the palette's (768 bytes) colour nearest r, g, b.
int V_NearestColour(const byte* pal, int r, int g, int b);

// The screens' letters in a colour of their own: each of the palette's
// colours (768 bytes) to its brightness in r, g, b. table: 256 entries.
void V_TintTable(const byte* playpal, byte* table, int r, int g, int b);
// The tints every screen uses: what is chosen, headings, and the rest.
struct V_Tints
{
    byte white[256], gold[256], grey[256], dim[256];
};
void V_MakeTints(const byte* playpal, V_Tints& tints);

// The text height buttons are made for (the HUD font's capitals).
constexpr int kButtonHeight = 7;

// How far text moves on after the button c (its width and a gap). large:
// the bigger shoulder buttons (the launcher's tab row).
int V_ButtonAdvance(char c, bool large = false);

// Draws the button c into screens[0] with its top-left at (x, y), in the
// frame's pixels, clipped to the frame; colours from `playpal` (768 bytes:
// the palette the frame is shown with), through V_PatchRemap.
void V_DrawButton(int x, int y, char c, const byte* playpal, bool large = false);
// The same with (x, y) in the classic 320x200 screen, as the patches of the
// text it is in (V_ClassicX, V_ClassicY).
void V_DrawClassicButton(int x, int y, char c, const byte* playpal);

} // namespace engine
