// SPDX-License-Identifier: GPL-2.0-or-later
//
// Small text helpers for the launcher's files (servers.txt, bots.txt...).
//
#pragma once

#include <string>
#include <vector>

namespace engine::launcher {

// A small file's text (none, or over 64 KB: empty).
std::string readSmallText(const std::string& path);
// Without the spaces (and control characters) at either end.
std::string trimmed(const std::string& text);
// A file's lines (servers.txt, bots.txt, mods.txt...), each split by tabs
// and trimmed; blank lines left out.
std::vector<std::vector<std::string>> tabbedLines(const std::string& text);

} // namespace engine::launcher
