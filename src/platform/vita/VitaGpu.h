// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Vita's graphics (libvita2d, over GXM): started once, by whichever
// needs it first: the video, or a system dialog shown before it (there may
// be no game yet).
//
#pragma once

#include <functional>

namespace vita::gpu {

constexpr int kScreenWidth = 960;
constexpr int kScreenHeight = 544;

// Starts libvita2d (again: nothing).
void init();

// The system's dialogs (text entry, messages) draw themselves over the
// screen: frames are shown, black under the dialog, while `open` is true.
void runDialog(const std::function<bool()>& open);

} // namespace vita::gpu
