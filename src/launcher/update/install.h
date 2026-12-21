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
// The same for an EBOOT.PBP downloaded alone (`eboot`: the releases before
// 1.6.0): it, checked, as EBOOT.NEW; then as the ZIP's (steps 2, 3, 5).
bool InstallProgram(const std::string& eboot, const std::string& folder, const std::string& running,
                    std::string& error);

// The kept one's folder: `folder` ("ms0:/PSP/GAME/DOOM/") with _PREV
// ("ms0:/PSP/GAME/DOOM_PREV/").
std::string PreviousFolder(const std::string& folder);

// A PBP (`pbp`: its first bytes at least, header and PARAM.SFO) with its
// PARAM.SFO's title made `title` (127 characters at most): the PARAM.SFO
// made again, its title's field as big as the PSP's allow (builds make it
// only as big as their own title: "DOOM", 8 bytes), the sections after it
// moved along (by whole 64 bytes: as aligned as they were). `out`: the
// new header and PARAM.SFO, then what of `pbp` came after its PARAM.SFO.
// False: not a PBP, or no title in it.
bool RetitlePbp(const std::string& pbp, const std::string& title, std::string& out);
// The title a PBP's PARAM.SFO has ("" none).
std::string PbpTitle(const std::string& pbp);

} // namespace engine::launcher
