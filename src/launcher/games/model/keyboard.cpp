// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/model/keyboard.h"

#include <algorithm>
#include <cstring>

namespace engine::launcher {

namespace {

// (Capitals: the game's font has no others. What an address needs is on the
// first page, all of it.)
constexpr const char* kLetters[Keyboard::kRows] = {
    "1234567890",
    "QWERTYUIOP",
    "ASDFGHJKL:",
    "ZXCVBNM.-'",
};
constexpr const char* kSymbols[Keyboard::kRows] = {
    "1234567890",
    "!?&()+=/,;",
    "\"#$%*<>@_^",
    "[]\\`.-':  ",
};

} // namespace

Keyboard::Keyboard(std::string text, std::size_t most, bool onDigits)
    : text_(std::move(text)), most_(most), caret_(0), row_(onDigits ? 0 : 1), column_(0)
{
    text_.resize(std::min(text_.size(), most_));
    caret_ = text_.size();
}

char Keyboard::key(int row, int column) const
{
    return (symbols_ ? kSymbols : kLetters)[row][column];
}

void Keyboard::move(int right, int down)
{
    const int row = row_, column = column_;
    do {
        row_ = (row_ + down + kRows) % kRows;
        column_ = (column_ + right + kColumns) % kColumns;
    } while (key(row_, column_) == ' ' && (row_ != row || column_ != column));
}

bool Keyboard::type()
{
    const char c = key(row_, column_);
    return c != ' ' && insert(c);
}

bool Keyboard::insert(char c)
{
    if (text_.size() >= most_)
        return false;
    text_.insert(text_.begin() + static_cast<std::ptrdiff_t>(caret_), c);
    ++caret_;
    return true;
}

bool Keyboard::erase()
{
    if (caret_ == 0)
        return false;
    --caret_;
    text_.erase(text_.begin() + static_cast<std::ptrdiff_t>(caret_));
    return true;
}

void Keyboard::moveCaret(int by)
{
    if (by < 0)
        caret_ -= std::min<std::size_t>(caret_, static_cast<std::size_t>(-by));
    else
        caret_ = std::min(text_.size(), caret_ + static_cast<std::size_t>(by));
}

void Keyboard::turn()
{
    symbols_ = !symbols_;
    if (key(row_, column_) == ' ')
        move(-1, 0);
}

} // namespace engine::launcher
