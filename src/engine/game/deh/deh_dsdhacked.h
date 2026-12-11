// SPDX-License-Identifier: GPL-2.0-or-later
//
// DSDHacked's numbers (MBF21 patches add frames and things by any number):
// where each is in the tables, and the arguments of actions that are such
// numbers.
//
#pragma once

#include <string>

namespace engine::deh {

// DSDHacked: a patch may number new frames, things, sprites and sounds
// past the original tables (they grow), up to this.
constexpr long kMaxIndex = 1 << 20;

// A frame's place in the table, by its number (0 up to kMaxIndex), the
// table grown to have it.
int frameIndex(long number);
// A thing's place, counted from 1, by DeHackEd's number (from 1).
int thingNumber(long number);

// What a patch gave the frame at `place`: an argument (Args1 is 0), and
// Unknown 1. Some actions' are frames' or things' numbers.
void noteArgument(long place, int argument, long value);
void noteUnknown1(long place, long value);

// After each patch: the arguments actions take when none are set, then the
// numbers noted, made places. (Afresh each time: a later patch may set the
// action or the number.)
void applyArguments();

// A thing was given MBF's TOUCHY, BOUNCES or FRIEND (DEH_UsesMbfFlags).
void noteMbfFlags();
bool usesMbfFlags();

} // namespace engine::deh
