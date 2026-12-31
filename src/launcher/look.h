// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's look: a game's palette, colour map, title picture and font
// (read from its WAD: nothing of the game is loaded yet), and the launcher's
// drawing into screens[0] with them: patches, text (the pad's buttons where
// it names them), the dimmed background.
//
#pragma once

#include "render/v_buttons.h"

#include <cstdint>
#include <string>
#include <vector>

namespace engine::launcher {

// (Its letters in other colours, made from its palette: V_Tints.)
struct Look : V_Tints
{
    std::vector<std::uint8_t> playpal;  // 768 bytes (the first palette)
    std::vector<std::uint8_t> colormap; // 34 x 256
    std::vector<std::uint8_t> picture;  // TITLEPIC (or INTERPIC): a patch, or raw 320x200
    std::vector<std::uint8_t> font[64]; // STCFN033..STCFN096 ('!'..'`')
    std::uint8_t whiteIndex = 0;        // the palette's whitest colour (frames, underlines)
    bool ok = false;
};

// The palette's colour nearest to r, g, b.
int nearest(const std::vector<std::uint8_t>& pal, int r, int g, int b);

// The look of a game (its IWAD's path), read once.
const Look& lookOf(const std::string& iwad);
// Lets go of them all, pictures and fonts (the launcher is done).
void closeLooks();

// Draws a patch (column posts), clipped to the screen. False if the data
// is not a patch.
bool drawPatch(const std::vector<std::uint8_t>& patch, int x, int y, const std::uint8_t* translate);

// The launcher's font: one game's, whatever game's look is shown (the
// letters would change shape between id's games and Freedoom); null until
// chosen (Launcher), and then a look's own.
extern const Look* g_fontLook;

// Character c's glyph (33 + c), or null if there is none.
const std::vector<std::uint8_t>* glyph(const Look& look, int c);
// The colour of the launcher's letters, as this look shows them: their hue,
// and how strong it is (0: grey letters). For what should go with them.
struct FontHue
{
    double hue = 0, saturation = 0; // degrees; 0 to 1
    // A shade of it: `strength` of its saturation, so light (0 to 1), as the
    // nearest of the look's colours.
    std::uint8_t shade(const Look& look, double strength, double light) const;
};
FontHue fontHue(const Look& look);
int textWidth(const Look& look, const std::string& text);
// Cut to fit `width` pixels, with "..." when shortened.
std::string fit(const Look& look, std::string text, int width);
// A pad button, as text (v_buttons.h).
std::string button(PadGlyph g);
// The text, with the pad's buttons where it names them (v_buttons.h).
void drawText(const Look& look, int x, int y, const std::string& text, const std::uint8_t* color);

constexpr int kRowHeight = 10;
// The bottom lines' top: what a screen shows above them has the room down
// to it (the UI's room: more rows on a taller one).
inline int footerTop()
{
    return V_HintNoteY() - 2;
}
// The bottom lines' margins, left and right: the same on every screen.
constexpr int kFooterEdge = kHintEdge;

// The game's picture, dimmed so the text reads over it.
// `art`: the picture shown (null: the look's own; a wider one of the same
// game's, its other versions': launcher's widestArt).
void drawBackground(const Look& look, const std::vector<std::uint8_t>* art = nullptr);
// A picture's width (a raw classic screen's 320, a patch's own; 0: neither).
int artWidth(const std::vector<std::uint8_t>& picture);

// A PNG made a picture for `look`'s background: `width` wide (its shape
// kept, black round it) and the screen's height, in its palette (a patch);
// empty if it is not one ReadPng reads.
std::vector<std::uint8_t> pngPicture(const std::string& path, const Look& look, int width);

} // namespace engine::launcher
