// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's keyboard on the screen (model/keyboard): it comes up from
// the bottom over the lower half, what it is for still in view above, and is
// worked with the console's buttons. (The system's own covers everything,
// and looks like another program.)
//
#include "launcher/launcher_class.h"

#include "launcher/games/model/keyboard.h"

namespace engine::launcher {

namespace {

constexpr int kPanelTop = 96; // when it is up
constexpr int kKeyWide = 24, kKeyHigh = 13;
constexpr int kKeysTop = 24;              // from the panel's top
constexpr std::uint64_t kComing = 180000; // how long it takes to come up (us)

} // namespace

auto Launcher::drawKeyboard(const Look& look, const Keyboard& keys, const std::string& title,
                            bool blink) -> void
{
    constexpr int top = kPanelTop;
    const auto fill = [](int x0, int y0, int x1, int y1, int colour) {
        V_UiFill(x0, y0, x1 - x0, y1 - y0, static_cast<std::uint8_t>(colour));
    };
    const std::vector<std::uint8_t>& pal = look.playpal;
    // (In the colour of the launcher's letters: SETTINGS, FONT.)
    const FontHue& hue = keyboardHue_;
    const int back = hue.shade(look, 0.14, 0.07), edge = hue.shade(look, 0.4, 0.45);
    const int keyColour = hue.shade(look, 0.3, 0.15), chosenColour = hue.shade(look, 1, 0.3);
    fill(0, top, V_UiWidth(), V_UiHeight(), back);
    fill(0, top, V_UiWidth(), top + 1, edge);

    // What is typed, its end in view (else the caret); the title while empty.
    constexpr int kLeft = 10;
    const int right = V_UiWidth() - kLeft;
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
        fill(x, top + 7, x + 1, top + 17, hue.shade(look, 1, 0.64));
    }

    const int keysLeft = (V_UiWidth() - Keyboard::kColumns * kKeyWide) / 2;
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
    const std::vector<Hint> hints = {{V_ConfirmButton(), "TYPE"},
                                     {PadGlyph::Square, "DELETE"},
                                     {PadGlyph::Triangle, "SPACE"},
                                     {V_BackButton(), "CANCEL"},
                                     {PadGlyph::Start, "DONE"}};
    for (const V_PlacedHint& p :
         V_PlaceHints(hints, "", V_UiWidth(),
                      [&look](const std::string& text) { return textWidth(look, text); }))
        drawText(look, p.x, V_UiHeight() - 11, fit(look, p.text, p.room), look.grey);
    const std::string more = "SELECT: " + std::string(keys.symbols() ? "LETTERS" : "SIGNS");
    drawText(look, keysLeft, top + kKeysTop + Keyboard::kRows * kKeyHigh + 2,
             button(PadGlyph::L) + button(PadGlyph::R) + " MOVE IN THE TEXT", look.grey);
    drawText(look, V_UiWidth() - keysLeft - textWidth(look, more),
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
    // Its sounds had now: the first of each is read from the Memory Stick.
    loadSounds({"DSPSTOP", "DSTINK", "DSPISTOL", "DSSWTCHX"});
    // What is behind it, and the keys: each drawn only as it changes, and a
    // frame is the two put together (it slides up as one picture). Behind it
    // `changed` changes things a moment after a key: the letter shows first.
    // (In the frame's pixel rows: the panel's top is the UI's kPanelTop.)
    const std::size_t wide = static_cast<std::size_t>(SCREENPITCH); // (a row, in memory)
    const int panelRow = V_UiNow().top + kPanelTop * V_UiScale();
    const std::size_t panelAt = wide * static_cast<std::size_t>(panelRow),
                      screen = wide * static_cast<std::size_t>(SCREENHEIGHT);
    std::vector<byte> behind, panel;
    bool panelDrawn = false, blinked = false;
    std::uint64_t opened = 0; // when it began to come up
    int tell = 0;             // frames until `changed` is told (0: nothing to tell)
    // (How quick it is, for the log: a frame's work, its waits left out.)
    std::uint64_t worked = 0, longest = 0;
    for (int frame = 0;; ++frame) {
        const std::uint64_t began = platform::system().microseconds();
        if (platform::system().quitRequested())
            platform::system().exit();
        const std::uint32_t buttons = padButtons();
        const std::uint32_t pressed = buttons & ~previous;
        held = buttons && buttons == previous ? held + 1 : 0;
        previous = buttons;
        // (Held: again and again, but for what ends it.)
        const bool repeat = held > 22 && held % 6 == 0;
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
            tell = changed ? 4 : 0;
        } else if (tell > 0 && --tell == 0) {
            changed(keys.text());
            behind.clear();
        }
        const bool done = down(PadButton::Start);
        if (done || down(cancel)) {
            if (done)
                text = keys.text();
            if (tell > 0)
                changed(keys.text());
            sound(done ? "DSPISTOL" : "DSSWTCHX");
            const std::uint64_t average = worked / static_cast<std::uint64_t>(std::max(1, frame));
            I_Printf("launcher: keyboard: %d frames, %u.%u ms of work each, %u at most\n", frame,
                     static_cast<unsigned>(average / 1000),
                     static_cast<unsigned>(average / 100 % 10),
                     static_cast<unsigned>(longest / 1000));
            return done;
        }
        if (behind.empty()) {
            draw();
            behind.assign(screens[0], screens[0] + screen);
        }
        if (opened == 0)
            keyboardHue_ = fontHue(*shown_);
        if (const bool blink = frame / 30 % 2 == 0;
            !panelDrawn || pressed || repeat || blink != blinked) {
            drawKeyboard(*shown_, keys, title, blink);
            panel.assign(screens[0] + panelAt, screens[0] + screen);
            panelDrawn = true;
            blinked = blink;
        }
        if (opened == 0)
            opened = platform::system().microseconds();
        // (Quick at first, then slower: by the clock, however long a frame.)
        const double left =
            1.0 - std::min(1.0, static_cast<double>(platform::system().microseconds() - opened) /
                                    static_cast<double>(kComing));
        const std::size_t hidden =
            wide *
            static_cast<std::size_t>(std::lround((SCREENHEIGHT - panelRow) * left * left * left));
        std::copy(behind.begin(), behind.begin() + static_cast<std::ptrdiff_t>(panelAt + hidden),
                  screens[0]);
        std::copy(panel.begin(), panel.end() - static_cast<std::ptrdiff_t>(hidden),
                  screens[0] + panelAt + hidden);
        const std::uint64_t spent = platform::system().microseconds() - began;
        worked += spent;
        longest = std::max(longest, spent);
        platform::video().present(screens[0]);
        AT_Frame();
        // (The display's refresh is waited for as the frame is shown, and a
        // download goes on meanwhile; where it is not, the wait is here.)
        const std::uint64_t taken = platform::system().microseconds() - began;
        platform::system().sleepMicroseconds(
            taken < 10000 ? static_cast<std::uint32_t>(16000 - taken) : 1000);
    }
}

} // namespace engine::launcher
