// SPDX-License-Identifier: GPL-2.0-or-later
//
// Who has the C++ heap: every block of the global operator new counted to
// an owner (the launcher, the game, its level, the hardware renderer's
// geometry and images, audio, the network), the one set while it was made
// (MemScope); its free counted back to the same. The log tells it as each
// level loads (M_LogMemory): what each part of the game keeps, and what a
// level leaves behind it (a level's own should go with it). The zone (Doom's
// own allocator, core/z_zone) is one block of it, told apart.
// (Not under AddressSanitizer: its checks see every block as it is.)
//
#pragma once

#include <cstddef>

namespace engine {

enum class MemOwner : unsigned char
{
    Other, // the program's own, made at start-up or by no scope
    Launcher,
    Game,       // a game's, outside its levels
    Level,      // a level's (P_SetupLevel and what it makes)
    HwGeometry, // the hardware renderer's level geometry
    HwImages,   // its images (walls, flats, sprites as the chip takes them)
    Audio,
    Network,
    Play,   // made as the game ticks (G_Ticker)
    Render, // made as a frame is drawn (D_Display)
    Count,
};

// While it lives, new blocks are counted to `owner` (the one before after).
class MemScope
{
public:
    explicit MemScope(MemOwner owner);
    ~MemScope();
    MemScope(const MemScope&) = delete;
    MemScope& operator=(const MemScope&) = delete;

private:
    MemOwner saved_;
};

// The bytes each owner has now (0 each where not counted: a sanitizer
// build).
std::size_t M_MemoryOf(MemOwner owner);
// The C++ heap's owners in the log, `when` ("before MAP13"), with the
// zone's size and the heap's largest free block.
void M_LogMemory(const char* when);

} // namespace engine
