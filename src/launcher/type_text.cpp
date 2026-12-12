// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's keyboard on the screen (model/keyboard): it comes up from
// the bottom over the lower half, what it is for still in view above, and is
// worked with the console's buttons. (The system's own covers everything,
// and looks like another program.)
//
#include "launcher/launcher_class.h"

#include "launcher/model/keyboard.h"

namespace engine::launcher {

namespace {

constexpr int kPanelTop = 96; // when it is up
constexpr int kKeyWide = 24, kKeyHigh = 13;
constexpr int kKeysTop = 24; // from the panel's top
constexpr int kComing = 7;   // frames it takes to come up

} // namespace

auto Launcher::drawKeyboard(const Look& look, const Keyboard& keys, const std::string& title,
                            int down, bool blink) -> void
{
    const int top = kPanelTop + down;
    const auto fill = [](int x0, int y0, int x1, int y1, int colour) {
        for (int y = std::max(y0, 0); y < std::min(y1, SCREENHEIGHT); ++y)
            for (int x = std::max(x0, 0); x < std::min(x1, SCREENWIDTH); ++x)
                screens[0][y * SCREENWIDTH + x] = static_cast<std::uint8_t>(colour);
    };
    const std::vector<std::uint8_t>& pal = look.playpal;
    const int back = nearest(pal, 24, 18, 16), edge = nearest(pal, 140, 120, 100);
    const int keyColour = nearest(pal, 52, 40, 34), chosenColour = nearest(pal, 150, 20, 10);
    fill(0, top, SCREENWIDTH, SCREENHEIGHT, back);
    fill(0, top, SCREENWIDTH, top + 1, edge);

    // What is typed, its end in view (else the caret); the title while empty.
    constexpr int kLeft = 10;
    const int right = SCREENWIDTH - kLeft;
    fill(kLeft - 4, top + 5, right + 4, top + 19, nearest(pal, 0, 0, 0));
    std::size_t from = 0;
    while (from < keys.caret() &&
           textWidth(look, keys.text().substr(from, keys.caret() - from)) > right - kLeft - 8)
        ++from;
    const std::string shown = keys.text().substr(from);
    if (keys.text().empty())
        drawText(look, kLeft + 4, top + 8, fit(look, title, right - kLeft - 4), look.grey);
    else
        drawText(look, kLeft, top + 8, fit(look, shown, right - kLeft), look.white);
    if (blink) {
        const int x = kLeft + textWidth(look, keys.text().substr(from, keys.caret() - from));
        fill(x, top + 7, x + 1, top + 17, nearest(pal, 255, 200, 60));
    }

    const int keysLeft = (SCREENWIDTH - Keyboard::kColumns * kKeyWide) / 2;
    for (int r = 0; r < Keyboard::kRows; ++r)
        for (int c = 0; c < Keyboard::kColumns; ++c) {
            const char key = keys.key(r, c);
            if (key == ' ')
                continue;
            const int x = keysLeft + c * kKeyWide, y = top + kKeysTop + r * kKeyHigh;
            const bool chosen = r == keys.row() && c == keys.column();
            fill(x + 1, y, x + kKeyWide - 1, y + kKeyHigh - 1, chosen ? chosenColour : keyColour);
            const std::string letter(1, key);
            drawText(look, x + (kKeyWide - textWidth(look, letter)) / 2, y + 3, letter,
                     chosen ? look.white : nullptr);
        }
    if (down > 0)
        return;
    const std::vector<Hint> hints = {{V_ConfirmButton(), "TYPE"},
                                     {PadGlyph::Square, "DELETE"},
                                     {PadGlyph::Triangle, "SPACE"},
                                     {V_BackButton(), "CANCEL"},
                                     {PadGlyph::Start, "DONE"}};
    for (const V_PlacedHint& p :
         V_PlaceHints(hints, "", SCREENWIDTH,
                      [&look](const std::string& text) { return textWidth(look, text); }))
        drawText(look, p.x, SCREENHEIGHT - 11, fit(look, p.text, p.room), look.grey);
    const std::string more = "SELECT: " + std::string(keys.symbols() ? "LETTERS" : "SIGNS");
    drawText(look, keysLeft, top + kKeysTop + Keyboard::kRows * kKeyHigh + 2,
             button(PadGlyph::L) + button(PadGlyph::R) + " MOVE IN THE TEXT", look.grey);
    drawText(look, SCREENWIDTH - keysLeft - textWidth(look, more),
             top + kKeysTop + Keyboard::kRows * kKeyHigh + 2, more, look.grey);
}

auto Launcher::typeText(const std::string& title, std::string& text, std::size_t most,
                        platform::Input::TextKind kind,
                        const std::function<void(const std::string&)>& changed) -> bool
{
    if (AT_TypesItself()) // (a test's script says what is typed)
        return platform::input().editText(title, text, most, kind);
    Keyboard keys(text, most, kind == platform::Input::TextKind::Address);
    const bool crossConfirms = platform::input().confirmButton() == platform::ConfirmButton::South;
    const auto confirm = crossConfirms ? platform::PadButton::South : platform::PadButton::East;
    const auto cancel = crossConfirms ? platform::PadButton::East : platform::PadButton::South;
    std::uint32_t previous = ~0u; // (what opened it is still down)
    int held = 0;
    for (int frame = 0;; ++frame) {
        if (platform::system().quitRequested())
            platform::system().exit();
        const std::uint32_t buttons = padButtons();
        const std::uint32_t pressed = buttons & ~previous;
        held = buttons && buttons == previous ? held + 1 : 0;
        previous = buttons;
        // (Held: again and again, but for what ends it.)
        const bool repeat = held > 18 && held % 4 == 0;
        const auto down = [&](platform::PadButton b, bool repeats = false) {
            return ((pressed | (repeats && repeat ? buttons : 0u)) &
                    static_cast<std::uint32_t>(b)) != 0;
        };
        using platform::PadButton;
        const int right =
            (down(PadButton::Right, true) ? 1 : 0) - (down(PadButton::Left, true) ? 1 : 0);
        const int below =
            (down(PadButton::Down, true) ? 1 : 0) - (down(PadButton::Up, true) ? 1 : 0);
        if (right || below) {
            keys.move(right, below);
            sound("DSPSTOP");
        }
        bool typed = false;
        if (down(confirm, true))
            typed = keys.type();
        else if (down(PadButton::West, true))
            typed = keys.erase();
        else if (down(PadButton::North, true))
            typed = keys.insert(' ');
        else if (down(PadButton::LShoulder, true))
            keys.moveCaret(-1);
        else if (down(PadButton::RShoulder, true))
            keys.moveCaret(1);
        else if (down(PadButton::Select))
            keys.turn();
        if (typed) {
            sound("DSTINK");
            if (changed)
                changed(keys.text());
        }
        const bool done = down(PadButton::Start);
        if (done || down(cancel)) {
            if (done)
                text = keys.text();
            sound(done ? "DSPISTOL" : "DSSWTCHX");
            return done;
        }
        draw();
        const int coming = std::max(0, kComing - frame);
        drawKeyboard(*shown_, keys, title,
                     (SCREENHEIGHT - kPanelTop) * coming * coming / (kComing * kComing),
                     frame / 20 % 2 == 0);
        platform::video().present(screens[0]);
        AT_Frame();
        platform::system().sleepMicroseconds(15000);
    }
}

} // namespace engine::launcher
