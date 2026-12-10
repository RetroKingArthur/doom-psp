// SPDX-License-Identifier: GPL-2.0-or-later
//
// Small text helpers for the launcher's files (servers.txt, bots.txt...).
//
#pragma once

#include <string>

namespace engine::launcher {

// A small file's text (none, or over 64 KB: empty).
std::string readSmallText(const std::string& path);
// Without the spaces (and control characters) at either end.
std::string trimmed(const std::string& text);

} // namespace engine::launcher
