// SPDX-License-Identifier: GPL-2.0-or-later
//
// What belongs to one game, and goes when it is left.
//
// The program outlives its games: QUIT GAME goes back to the launcher,
// which starts the next one (game/d_session). The engine keeps its state in
// variables of its files, as Doom did; each file names those that are a
// game's, after their definitions:
//
//   PER_GAME(g_things, g_count);
//
// Leaving a game puts each back as the program started it: plain data as it
// was, an object as a new one; what it held is freed.
// In a function, for its static variables, the same (their first value is
// the one at the function's first run).
//
// What is made again rather than copied back (a big table, pointers into
// one), by a function run once the others are as they were:
//
//   PER_GAME_REMADE(makeTables);
//
// Not named: what is the program's (the screen, the audio device, the log),
// constant tables, and scratch space written before it is read. A variable
// missed is found by the dev repo's tools/gamestest.sh, which compares the
// engine's memory before a game and after it.
//
#pragma once

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace engine {

template <typename T, typename = void>
struct IsContainer : std::false_type
{};
template <typename T>
struct IsContainer<T, std::void_t<typename T::value_type, decltype(std::declval<T>().empty())>>
    : std::true_type
{};

class PerGame
{
public:
    template <typename... T>
    explicit PerGame(T&... variables)
    {
        (add(variables), ...);
    }
    PerGame(const PerGame&) = delete;
    PerGame& operator=(const PerGame&) = delete;

    // Every variable named, as the program started it. (The last named
    // first. Nothing may be using them: see d_session.)
    static void resetAll();
    static int count();

private:
    // A variable that is not plain data is ended and made anew, as its type
    // starts. (One with a first value of its own is remade by its file:
    // PER_GAME_REMADE.)
    using Remake = void (*)(void* variable);
    template <typename T>
    static void remake(void* variable)
    {
        std::destroy_at(static_cast<T*>(variable));
        ::new (variable) T();
    }

    template <typename T>
    static void add(T& variable)
    {
        static_assert(!std::is_const_v<T>, "a constant is not a game's");
        if constexpr (std::is_trivially_copyable_v<T>)
            addBytes(static_cast<void*>(std::addressof(variable)), sizeof(T));
        else if constexpr (std::is_array_v<T>)
            for (auto& element : variable)
                add(element);
        else {
            if constexpr (IsContainer<T>::value)
                if (!variable.empty())
                    notEmpty(__PRETTY_FUNCTION__);
            addObject(static_cast<void*>(std::addressof(variable)), &remake<T>);
        }
    }

    // (Out of line: hundreds of variables go through them. What is kept is
    // the program's, never freed.)
    static void addBytes(void* variable, std::size_t size);
    static void addObject(void* variable, Remake remake);
    [[noreturn]] static void notEmpty(const char* what);
};

// See PER_GAME_REMADE.
class PerGameRemade
{
public:
    explicit PerGameRemade(void (*make)());
};

#define PER_GAME_NAME2(line) perGame_##line
#define PER_GAME_NAME(line)  PER_GAME_NAME2(line)
#define PER_GAME(...)                                                                              \
    [[maybe_unused]] static const ::engine::PerGame PER_GAME_NAME(__LINE__)                        \
    {                                                                                              \
        __VA_ARGS__                                                                                \
    }

#define PER_GAME_REMADE(make)                                                                      \
    [[maybe_unused]] static const ::engine::PerGameRemade PER_GAME_NAME(__LINE__)                  \
    {                                                                                              \
        make                                                                                       \
    }

} // namespace engine
