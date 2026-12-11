// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/deh/deh_dsdhacked.h"

#include "core/deh_tables.h"
#include "core/per_game.h"
#include "game/deh/deh_fields.h"

#include <unordered_map>
#include <vector>

namespace engine::deh {

namespace {

// A frame's place in the table, from the number a patch gives it. Up to
// kDenseFrames a number is its own place (the original frames, DEHEXTRA's
// 1089-3999). Past it, a number gets the table's next place the first time
// a patch names it: patches number new frames anywhere (Crispy and Brutal's
// from 70001, its add-ons' up to 120292), and filling the table up to them
// would take megabytes of the PSP's memory (72 bytes a frame). Every frame
// a patch names goes through here: its section, Next frame, things' and
// weapons' frames, [CODEPTR], and the frames actions jump to
// (applyArguments).
constexpr long kDenseFrames = 4000;
std::unordered_map<long, int> g_frameIndex;

// The same for things, by DeHackEd's numbers (1 the player; the table's
// place is one less). Crispy and Brutal's new things are 70001-70127: a
// table up to them would take 11.5 MB (164 bytes a thing), and every map
// thing placed would be looked for through all of it. Every thing a patch
// names goes through here: its section, Dropped item, and the things
// actions spawn (applyArguments).
constexpr long kDenseThings = 1000;
std::unordered_map<long, int> g_thingNumber;

// The arguments patches gave frames: which of them (a bit each: the
// defaults go to the others), and Args1 and Unknown 1 as written.
struct Given
{
    unsigned char arguments = 0;
    bool unknown1 = false;
    long args1Value = 0, unknown1Value = 0;
};
std::vector<Given> g_given; // by the frame's place
bool g_usesMbfFlags = false;

Given& given(long place)
{
    if (g_given.size() <= static_cast<std::size_t>(place))
        g_given.resize(static_cast<std::size_t>(place) + 1);
    return g_given[static_cast<std::size_t>(place)];
}

// The named action a frame has, or null.
const NamedAction* actionOf(const state_t& state)
{
    if (!state.action.mobj && !state.action.psp)
        return nullptr;
    for (const Standard* standard : kStandards)
        for (const NamedAction& a : standard->actions)
            if (state.action.mobj == a.action.mobj && state.action.psp == a.action.psp)
                return &a;
    return nullptr;
}

// A number that means a frame or a thing, as its place (others as they are).
long placeOf(Means means, long number)
{
    const bool inRange = number >= 1 && number < kMaxIndex;
    if (means == Means::Frame && (number == 0 || inRange))
        return frameIndex(number);
    if (means == Means::Thing && inRange)
        return thingNumber(number);
    return number;
}

} // namespace

int frameIndex(long number)
{
    if (number < kDenseFrames) {
        if (number >= numstates)
            DEH_GrowStates(static_cast<int>(number + 1));
        return static_cast<int>(number);
    }
    const auto [it, added] = g_frameIndex.try_emplace(number, numstates);
    if (added)
        DEH_GrowStates(numstates + 1);
    return it->second;
}

int thingNumber(long number)
{
    if (number <= kDenseThings) {
        if (number > nummobjtypes)
            DEH_GrowMobjInfo(static_cast<int>(number));
        return static_cast<int>(number);
    }
    const auto [it, added] = g_thingNumber.try_emplace(number, nummobjtypes + 1);
    if (added)
        DEH_GrowMobjInfo(nummobjtypes + 1);
    return it->second;
}

void noteArgument(long place, int argument, long value)
{
    Given& g = given(place);
    g.arguments |= static_cast<unsigned char>(1u << argument);
    if (argument == 0)
        g.args1Value = value;
}

void noteUnknown1(long place, long value)
{
    given(place).unknown1 = true;
    given(place).unknown1Value = value;
}

void applyArguments()
{
    for (int i = 0; i < numstates; ++i) {
        const NamedAction* action = actionOf(DEH_EditStates()[i]);
        if (!action || !action->hasDefaults)
            continue;
        const unsigned set =
            static_cast<std::size_t>(i) < g_given.size() ? g_given[i].arguments : 0;
        for (int a = 0; a < 8; ++a)
            if (!(set & (1u << a)))
                DEH_EditStates()[i].args[a] = action->defaults[a];
    }
    for (std::size_t i = 0; i < g_given.size(); ++i) {
        const Given g = g_given[i];
        if (!(g.arguments & 1) && !g.unknown1)
            continue;
        const NamedAction* action = actionOf(DEH_EditStates()[i]);
        // (placeOf may grow the tables: the frame is looked up after.)
        if (g.arguments & 1) {
            const long value = placeOf(action ? action->args1 : Means::Number, g.args1Value);
            DEH_EditStates()[i].args[0] = value;
        }
        if (g.unknown1) {
            const long value = placeOf(action ? action->unknown1 : Means::Number, g.unknown1Value);
            DEH_EditStates()[i].misc1 = value;
        }
    }
}

void noteMbfFlags()
{
    g_usesMbfFlags = true;
}

bool usesMbfFlags()
{
    return g_usesMbfFlags;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_frameIndex, g_thingNumber, g_given, g_usesMbfFlags);

} // namespace engine::deh
