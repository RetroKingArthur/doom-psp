// SPDX-License-Identifier: GPL-2.0-or-later
//
// LOGGING's diagnostics, all of them: what doom.log tells of a player's
// game beyond its own messages, so a problem can be found from the logs a
// player sends (PSP/PSPDOOM/DEBUG: the last three runs). Nothing private
// goes in (no names, no addresses: the platform's log file masks those).
//
//   at start, and as LOGGING is turned on   the machine (its model,
//       firmware, memory: platform::System's facts and state), the WADS
//       folder's files, the settings not at their defaults
//   with each performance report (every few seconds, d_perf)   the worst
//       frame and the hitches, the zone and what it purged, the machine's
//       state (its clock, battery, memory), the settings changed
//   at each hitch (a frame of play of 50 ms or more)   a line: how long,
//       the tics run, the lumps read and blocks purged in it
//
// The figures come from where they are kept: the zone's purges (Z_Purges),
// the WAD reads (W_ReadStats), the settings (M_ForEachIntSetting), the
// platform (systemFacts, systemState).
//
#pragma once

#include <cstdint>

namespace engine {

// LOGGING is on.
bool D_Logging();
// At start, and as LOGGING is turned on.
void D_DiagStart();
// Each frame shown (d_perf's PERF_FrameDone), at `now` (microseconds).
void D_DiagFrame(std::uint64_t now);
// With each performance report.
void D_DiagReport();

} // namespace engine
