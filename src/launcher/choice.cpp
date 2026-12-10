// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/choice.h"

#include "platform/Platform.h"

#include <algorithm>
#include <cstdint>

namespace engine::launcher {

namespace {

constexpr char kChoiceFile[] = "launch.txt";
// The game marked CURRENTLY PLAYING (Square in the list): the launcher
// opens on it.
constexpr char kPlayingFile[] = "playing.txt";

} // namespace

std::string choicePath()
{
    return platform::fileSystem().saveDirectory() + kChoiceFile;
}

std::string playingPath()
{
    return platform::fileSystem().saveDirectory() + kPlayingFile;
}

// The key in a file of the save directory (empty: none).
std::string keyIn(const std::string& path)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return {};
    std::string text(static_cast<std::size_t>(std::min<std::int64_t>(file->size(), 512)), '\0');
    if (!file->readExact(text.data(), text.size()))
        return {};
    while (!text.empty() && static_cast<unsigned char>(text.back()) <= ' ')
        text.pop_back();
    return text;
}

std::string rememberedKey()
{
    return keyIn(choicePath());
}

} // namespace engine::launcher
