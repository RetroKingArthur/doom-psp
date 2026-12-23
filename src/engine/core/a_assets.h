// SPDX-License-Identifier: GPL-2.0-or-later
//
// Our own files, in one place: those built into the program (cmake/Assets.cmake
// lists them: the UI's sprite sheet, the default player icons, the PSP's
// SoundFont), and, where a caller allows it, the player's own in their place:
// a file of the same name in the game's folder, ART/ (ms0:/PSP/GAME/DOOM/ART/
// ui.png: another look for the buttons, the same layout).
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace engine::assets {

// A file's bytes; empty (null) when there is none.
struct Bytes
{
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    explicit operator bool() const { return data != nullptr; }
};

// The built-in file `name` ("ui.png", "icons/HAWK.PNG", "soundfont.sf2"), in
// the program's memory for good (64-byte aligned); empty if none.
Bytes builtin(std::string_view name);

// The built-in files' names under `folder` ("icons/"), the folder left out
// ("HAWK.PNG").
std::vector<std::string> builtinNames(std::string_view folder);

// `name` as the player may have replaced it: the game folder's ART/<name>,
// read into `storage`, if it is there; else the built-in one. `replaced`:
// which it was.
Bytes read(std::string_view name, std::vector<std::uint8_t>& storage, bool* replaced = nullptr);

// Where read() looks first (the game folder's ART/<name>).
std::string replacementPath(std::string_view name);

} // namespace engine::assets
