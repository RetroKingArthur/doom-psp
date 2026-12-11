// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game's texts and names as patches change them.
//
#pragma once

#include <string>
#include <vector>

namespace engine::deh {

// The original sprite, sound and music names (Text blocks match them).
struct OriginalNames
{
    std::vector<std::string> sprites, sounds, music;
};

const OriginalNames& originalNames();

// A name kept for good (the tables hold pointers).
const char* keepName(const std::string& s);

// The original's text, or a sprite, sound or music name, by its new one.
void replaceText(const std::string& from, const std::string& to);

// A text by its [STRINGS] name, as the original has it; null: no such name.
const char* originalText(const std::string& name);
// A name other ports define for features this engine does not have: skipped
// quietly.
bool otherPortsString(const std::string& name);

} // namespace engine::deh
