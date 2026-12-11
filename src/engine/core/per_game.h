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
// Leaving a game puts each back as the program started it: a copy of its
// first value, or a new one (what cannot be copied); what it held is freed.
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

// Whether T can be copied; for a container, its elements too (a vector of
// what cannot be copied says it can).
template <typename T, typename = void>
struct CanCopy : std::is_copy_constructible<T>
{};
template <typename T>
struct CanCopy<T, std::void_t<typename T::value_type>>
    : std::bool_constant<std::is_copy_constructible_v<T> && CanCopy<typename T::value_type>::value>
{};
template <typename A, typename B>
struct CanCopy<std::pair<A, B>>
    : std::bool_constant<CanCopy<std::remove_const_t<A>>::value && CanCopy<B>::value>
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
    // first. Nothing may be using them: see D_UnloadGame.)
    static void resetAll();
    static int count();


private:
    struct Entry
    {
        virtual ~Entry() = default;
        virtual void reset() = 0;
        std::unique_ptr<Entry> next;
    };

    // Plain data, arrays of it too: its bytes (none kept when all are 0).
    struct Bytes final : Entry
    {
        Bytes(void* variable, std::size_t size);
        void reset() override;

        void* variable;
        std::size_t size;
        std::unique_ptr<unsigned char[]> first;
    };

    template <typename T>
    struct Copied final : Entry
    {
        explicit Copied(T& v) : variable(v), first(v) {}
        void reset() override
        {
            std::destroy_at(&variable);
            ::new (static_cast<void*>(&variable)) T(first);
        }
        T& variable;
        const T first;
    };

    template <typename T>
    struct Fresh final : Entry
    {
        explicit Fresh(T& v) : variable(v) {}
        void reset() override
        {
            std::destroy_at(&variable);
            ::new (static_cast<void*>(&variable)) T();
        }
        T& variable;
    };

    template <typename T>
    static void add(T& variable)
    {
        static_assert(!std::is_const_v<T>, "a constant is not a game's");
        if constexpr (std::is_trivially_copyable_v<T>)
            push(std::make_unique<Bytes>(&variable, sizeof variable));
        else if constexpr (std::is_array_v<T>)
            for (auto& element : variable)
                add(element);
        else if constexpr (CanCopy<T>::value)
            push(std::make_unique<Copied<T>>(variable));
        else
            push(std::make_unique<Fresh<T>>(variable));
    }

    static void push(std::unique_ptr<Entry> entry);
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
