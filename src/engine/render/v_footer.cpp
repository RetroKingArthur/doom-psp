// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_footer.h"

#include "core/doomdef.h"
#include "render/v_video.h"

#include <algorithm>

namespace engine {

std::string V_FitText(const V_Font& font, std::string text, int room)
{
    if (font.width(text) <= room)
        return text;
    while (!text.empty() && font.width(text + "...") > room)
        text.pop_back();
    return text + "...";
}

void V_DrawFooter(const V_Footer& footer, const V_Font& font)
{
    // The note, and what is at its right.
    int noteRoom = SCREENWIDTH - 2 * kHintEdge;
    const std::string right =
        !footer.noteRight.action.empty()
            ? std::string(1, V_ButtonChar(footer.noteRight.button)) + " " + footer.noteRight.action
            : footer.corner;
    if (!right.empty()) {
        const int width = font.width(right);
        font.draw(SCREENWIDTH - kHintEdge - width, V_HintNoteY(), right, V_Tone::Grey);
        noteRoom -= width + 12;
        if (footer.noteRight.action.empty() && !footer.cornerNews.empty()) {
            const int news = font.width(footer.cornerNews);
            font.draw(SCREENWIDTH - kHintEdge - width - 8 - news, V_HintNoteY(), footer.cornerNews,
                      V_Tone::Gold);
            noteRoom -= news + 8;
        }
    }
    if (!footer.note.empty())
        font.draw(kHintEdge, V_HintNoteY(), V_FitText(font, footer.note, noteRoom), footer.tone);
    for (const V_PlacedHint& p :
         V_PlaceHints(footer.hints, footer.instead, SCREENWIDTH, font.width)) {
        const std::string text = V_FitText(font, p.text, p.room);
        font.draw(p.x, V_HintLineY(), text, p.instead ? V_Tone::Gold : V_Tone::Grey);
        if (p.off && font.dark) {
            // Greyed out: the button and its word darkened.
            const int right = std::min(SCREENWIDTH, p.x + font.width(text));
            for (int y = V_HintLineY() - 1; y < std::min(SCREENHEIGHT, V_HintLineY() + 10); ++y)
                for (int x = std::max(0, p.x); x < right; ++x) {
                    byte& pixel = screens[0][y * SCREENPITCH + x];
                    pixel = font.dark[pixel];
                }
        }
    }
}

} // namespace engine
