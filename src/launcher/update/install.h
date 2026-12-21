// SPDX-License-Identifier: GPL-2.0-or-later
//
// UPDATE: a release's ZIP (downloaded and checked) put in place of the
// program running. The running copy is in memory, not read again: its file
// can be replaced under it; the new one runs from the next start.
//
//   1. its EBOOT.PBP unpacked beside the running one (EBOOT.NEW), checked
//      (CRC-32, a PSP program's header);
//   2. the running one kept, as another game in the PSP's menu: the
//      folder's name + _PREV (PSP/GAME/DOOM_PREV/), its title there
//      "<title> (<version>, PREVIOUS)": to go back to, should the new one
//      not do;
//   3. the new one put in its place: EBOOT.PBP to EBOOT.OLD, EBOOT.NEW to
//      EBOOT.PBP, EBOOT.OLD deleted (stopped anywhere, one whole EBOOT.PBP
//      or the other is there);
//   4. the ZIP's other files under its folder (WADS/SOUNDFONTS/...): only
//      those not there yet (nothing of the player's replaced);
//   5. the ZIP deleted.
//
#pragma once

#include <string>

namespace engine::launcher {

// `zip`'s program into `folder` (the running program's, ending in '/');
// `running`: its version ("1.8.0", for the kept one's title). False, with
// `error`: nothing changed but EBOOT.NEW gone (the running one in place).
bool InstallRelease(const std::string& zip, const std::string& folder, const std::string& running,
                    std::string& error);

// The kept one's folder: `folder` ("ms0:/PSP/GAME/DOOM/") with _PREV
// ("ms0:/PSP/GAME/DOOM_PREV/").
std::string PreviousFolder(const std::string& folder);

// A PBP's PARAM.SFO title made `title` (as long as its field allows): in
// `pbp`, its first bytes (header and PARAM.SFO at least). False: not a
// PBP, or no title in it.
bool SetPbpTitle(std::string& pbp, const std::string& title);
// The title a PBP's PARAM.SFO has ("" none).
std::string PbpTitle(const std::string& pbp);

} // namespace engine::launcher
