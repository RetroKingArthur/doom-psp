// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's keyboard: what is typed and where the cursors are, apart
// from how it is drawn (launcher/type_text). Worked with the console's own
// buttons: the d-pad chooses a key, one button types it, others delete, make
// a space, move in the text.
//
#pragma once

#include <cstddef>
#include <string>

namespace engine::launcher {

class Keyboard
{
public:
    static constexpr int kRows = 4, kColumns = 10;

    // `text` to change, at most `most` characters. onDigits: the first key
    // chosen is among the digits (an address).
    Keyboard(std::string text, std::size_t most, bool onDigits);

    const std::string& text() const { return text_; }
    std::size_t caret() const { return caret_; }
    int row() const { return row_; }
    int column() const { return column_; }
    char key(int row, int column) const; // (' ': none there)
    bool symbols() const { return symbols_; }

    void move(int right, int down); // to a key, around the ends
    bool type();                    // the key chosen; false: no more room
    bool insert(char c);
    bool erase(); // before the caret; false: nothing there
    void moveCaret(int by);
    void turn(); // letters, or the other signs

private:
    std::string text_;
    std::size_t most_;
    std::size_t caret_;
    int row_, column_;
    bool symbols_ = false;
};

} // namespace engine::launcher
