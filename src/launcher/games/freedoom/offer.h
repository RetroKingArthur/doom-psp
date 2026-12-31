// SPDX-License-Identifier: GPL-2.0-or-later
//
// GET FREEDOOM's offer: nothing to play found (no WADs yet), the system's
// own dialog asks whether to fetch Freedoom (launcher/freedoom); yes, the
// Wi-Fi up (the system's dialog, or the connection remembered), the loading
// wheel saying how the download goes (Circle stops it), and the system's
// dialog saying how it went. No game's graphics needed: there is none yet.
//
#pragma once

namespace engine::launcher {

// True: Freedoom's games put in WADS/ (the catalogue to be made again).
bool L_OfferFreedoom();

} // namespace engine::launcher
