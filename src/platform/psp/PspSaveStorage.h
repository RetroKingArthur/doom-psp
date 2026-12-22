// SPDX-License-Identifier: GPL-2.0-or-later
//
// Saved games through the system Savedata utility (sceUtilitySavedata).
//
// Each slot is a system save ("DOOMPSP00<game>SLOT<n>") with a title and
// description, so saves show up in the XMB's Saved Data list, work on
// Memory Stick and PSP Go internal storage, and are written by the system
// with its usual "do not remove the Memory Stick" handling. The game keeps
// its own slot menu, so the utility runs in its non-interactive
// AUTOSAVE/AUTOLOAD modes.
//
#pragma once

#include "../Platform.h"

#include <string>

namespace psp {

class PspSaveStorage final : public platform::SaveStorage
{
public:
    void setGame(const std::string& id, const std::string& title) override;
    bool write(int slot, const std::vector<std::uint8_t>& data, const Labels& labels) override;
    bool read(int slot, std::vector<std::uint8_t>& data) override;
    bool remove(int slot) override;
    // At start, before the zone: `spare` (memory to spare: not a PSP-1000's
    // 32 MB), the save's 705 KB buffer taken now and kept (low, the heap's
    // start); else taken for each operation.
    static void keepMemory(bool spare);

private:
    std::string gameId_;
    std::string gameTitle_ = "DOOM";
    // The save's icon (144 x 80) and background (480 x 272), made once from
    // the game's picture.
    std::vector<std::uint8_t> icon_;
    std::vector<std::uint8_t> background_;
};

} // namespace psp
