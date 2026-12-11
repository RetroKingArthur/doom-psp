// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/per_game.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

namespace engine {

namespace {

// (Filled by static initializers, in any order: made at its first use.)
template <typename Entry>
std::unique_ptr<Entry>& list()
{
    static std::unique_ptr<Entry> first;
    return first;
}

std::vector<void (*)()>& remade()
{
    static std::vector<void (*)()> functions;
    return functions;
}

int g_count = 0;

} // namespace

PerGameRemade::PerGameRemade(void (*make)())
{
    remade().push_back(make);
}

PerGame::Bytes::Bytes(void* v, std::size_t bytes) : variable(v), size(bytes)
{
    const auto* from = static_cast<const unsigned char*>(v);
    if (std::all_of(from, from + size, [](unsigned char b) { return b == 0; }))
        return;
    first = std::make_unique<unsigned char[]>(size);
    std::memcpy(first.get(), from, size);
}

void PerGame::Bytes::reset()
{
    if (first)
        std::memcpy(variable, first.get(), size);
    else
        std::memset(variable, 0, size);
}

void PerGame::push(std::unique_ptr<Entry> entry)
{
    entry->next = std::move(list<Entry>());
    list<Entry>() = std::move(entry);
    ++g_count;
}

void PerGame::resetAll()
{
    for (Entry* e = list<Entry>().get(); e; e = e->next.get())
        e->reset();
    for (void (*make)() : remade())
        make();
}

int PerGame::count()
{
    return g_count;
}

} // namespace engine
