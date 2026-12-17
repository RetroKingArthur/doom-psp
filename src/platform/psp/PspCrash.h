// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a crash leaves in the log. Without it an error nothing handles (no
// memory left, say) ends the program with no word, back at the XMB.
//
// The log gets the reason, the registers (a fault of the CPU's) and the
// addresses of the code on the stack: build/doom.map (the same build's)
// has the functions they are in.
//
#pragma once

namespace psp::crash {

// Errors no code handles: std::terminate, abort. For good, at start.
void watch();
// The CPU's faults too (a wild pointer), through the custom firmware's
// kernel bridge (KernelCall.c): once. Nothing without the bridge.
void watchFaults();

} // namespace psp::crash
