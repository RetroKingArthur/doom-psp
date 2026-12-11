// SPDX-License-Identifier: GPL-2.0-or-later
//
// What DEHACKED patches can change, as tables: each mod standard (DeHackEd's
// own format, Boom and MBF, MBF21, ID24, DSDA-Doom) names in a file of its
// own the fields, flags and actions it adds, and the reader (d_deh.cpp)
// looks them up. A new standard is a new file here and its line in
// kStandards.
//
#pragma once

#include "core/d_items.h"
#include "core/deh_misc.h"
#include "core/info.h"

#include <cstddef>
#include <string>

namespace engine::deh {

// A table of constants.
template <typename T>
struct List
{
    constexpr List() = default;
    template <std::size_t N>
    constexpr List(const T (&table)[N]) : first(table), count(N)
    {}
    constexpr const T* begin() const { return first; }
    constexpr const T* end() const { return first + count; }

    const T* first = nullptr;
    std::size_t count = 0;
};

// How a field's value is written, and what its setter is given.
enum class Takes
{
    Number, // a whole number
    Frame,  // a frame's: its place in the table (deh_dsdhacked)
    Thing,  // a thing's: its place, or -1 (0: none)
    Sprite, // a sprite's, the table grown to have it
    Flags,  // a number, or names joined by + | , or spaces: the bits
    Text,   // as written (setText)
};

struct NamedFlag
{
    const char* name;
    unsigned bits;
};

// Says what of a patch could not be applied (the reader adds where).
class Warnings
{
public:
    virtual void warn(const std::string& what) = 0;

protected:
    ~Warnings() = default;
};

// A field of a T (a thing, a frame, a weapon, the Misc section).
template <typename T>
struct Field
{
    const char* name; // lower case
    Takes takes;
    // Null: known, of no use in this engine.
    void (*set)(T& what, long value);
    // Takes::Flags: their names, and those a later standard added.
    List<NamedFlag> flags = {}, moreFlags = {};
    void (*setText)(T& what, const std::string& text, Warnings& warnings) = nullptr;
};

// A frame being changed: with its place, for what is kept beside it.
struct FrameEdit
{
    state_t& state;
    long place;
};

// What an action's argument is, when it is not just a number.
enum class Means
{
    Number,
    Frame, // a frame to go to
    Thing, // a thing to spawn
};

// An action ([CODEPTR]), by its name without A_.
struct NamedAction
{
    const char* name;
    actionf_t action;
    Means args1 = Means::Number;    // its first argument (Args1)
    Means unknown1 = Means::Number; // MBF's: Unknown 1
    // The arguments it takes when a patch leaves them unset.
    bool hasDefaults = false;
    long defaults[8] = {};
};

struct Standard
{
    const char* name;
    List<Field<mobjinfo_t>> things = {};
    List<Field<FrameEdit>> frames = {};
    List<Field<weaponinfo_t>> weapons = {};
    List<Field<DehMisc>> misc = {};
    List<NamedAction> actions = {};
};

extern const Standard kVanilla; // deh_vanilla.cpp
extern const Standard kBoom;    // deh_boom.cpp: Boom and MBF
extern const Standard kMbf21;   // deh_mbf21.cpp
extern const Standard kId24;    // deh_id24.cpp
extern const Standard kDsda;    // deh_dsda.cpp

inline const Standard* const kStandards[] = {&kVanilla, &kBoom, &kMbf21, &kId24, &kDsda};

// MBF's names for the Bits of things (deh_boom.cpp), beside the original's.
extern const List<NamedFlag> kBoomThingBits;

// The action a frame of the original game has (null: no such frame).
actionf_t originalAction(long frame);

// A field that is one member, set to the number given.
#define DEH_FIELD(text, takes, member)                                                             \
    {text, Takes::takes,                                                                           \
     [](auto& what, long value) { what.member = static_cast<decltype(what.member)>(value); }}

} // namespace engine::deh
