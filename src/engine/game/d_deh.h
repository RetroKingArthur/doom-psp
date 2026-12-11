// SPDX-License-Identifier: GPL-2.0-or-later
//
// DEHACKED patches: changes to the game's things, frames, weapons, ammo,
// values and text, from DEHACKED lumps and .deh files.
//
#pragma once

#include <climits>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

// The text to show for one of the game's strings (a message, a level name,
// a finale text, a menu question, a flat or lump name): a loaded patch's
// replacement for it, else the string itself.
const char* DEH_String(const char* original);
// A text by its [STRINGS] name (as patches have replaced it), or null.
const char* DEH_StringNamed(const char* name);

// Applies a patch's text (a DEHACKED lump or a .deh/.bex file); `source`
// names it in the warnings. Patches apply in the order loaded, each over
// the last.
void DEH_Apply(const char* text, std::size_t length, const char* source);

// A hash of every patch applied so far, in order: network games check
// that all players run the same.
std::uint32_t DEH_Fingerprint();

// A .deh or .bex file; false if it cannot be read.
bool DEH_LoadFile(const std::string& path);

// Every DEHACKED lump of the loaded WADs, in load order: of the WADs
// numbered `from` up to (not including) `to` (lumpinfo_t::source).
void DEH_LoadLumps(int from = 0, int to = INT_MAX);

// What patches had that this engine does not support (unknown sections,
// MBF code pointers, ...): "what (source, line n)".
const std::vector<std::string>& DEH_Warnings();

// Whether a patch applied said "Doom version = 2021" (MBF21).
bool DEH_DeclaresMbf21();
// Whether a patch gave a thing MBF's TOUCHY, BOUNCES or FRIEND flag.
bool DEH_UsesMbfFlags();

} // namespace engine
