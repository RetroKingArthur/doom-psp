// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/per_game.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace engine {

namespace {

struct Variable
{
    void* at;
    std::size_t size;               // plain data's
    const void* first;              // its first value (null, plain data: all 0)
    void (*remake)(void* variable); // null: plain data
};

// (Filled by static initializers, in any order: made at their first use.)
std::vector<Variable>& variables()
{
    // (Room for all at once: grown while a game plays, it would stay in the
    // middle of the memory the game gives back.)
    static std::vector<Variable> list = [] {
        std::vector<Variable> v;
        v.reserve(1200);
        return v;
    }();
    return list;
}

std::vector<void (*)()>& remade()
{
    static std::vector<void (*)()> functions;
    return functions;
}

} // namespace

PerGameRemade::PerGameRemade(void (*make)())
{
    remade().push_back(make);
}

void PerGame::addBytes(void* variable, std::size_t size)
{
    const auto* from = static_cast<const unsigned char*>(variable);
    unsigned char* first = nullptr;
    if (std::any_of(from, from + size, [](unsigned char b) { return b != 0; })) {
        first = new unsigned char[size];
        std::memcpy(first, from, size);
    }
    variables().push_back({variable, size, first, nullptr});
}

void PerGame::addObject(void* variable, Remake remake)
{
    variables().push_back({variable, 0, nullptr, remake});
}

void PerGame::notEmpty(const char* what)
{
    std::printf(
        "PER_GAME: a container with something in it at the start wants PER_GAME_REMADE: %s\n",
        what);
    std::abort();
}

void PerGame::resetAll()
{
    for (auto v = variables().rbegin(); v != variables().rend(); ++v) {
        if (v->remake)
            v->remake(v->at);
        else if (v->first)
            std::memcpy(v->at, v->first, v->size);
        else
            std::memset(v->at, 0, v->size);
    }
    for (void (*make)() : remade())
        make();
}

int PerGame::count()
{
    return static_cast<int>(variables().size());
}

} // namespace engine
