// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/model/text.h"

#include "platform/Platform.h"

namespace engine::launcher {

std::string readSmallText(const std::string& path)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file || file->size() > (64 << 10))
        return {};
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    return file->readExact(text.data(), text.size()) ? text : std::string();
}

std::string trimmed(const std::string& text)
{
    std::size_t a = 0, b = text.size();
    while (a < b && static_cast<unsigned char>(text[a]) <= ' ')
        ++a;
    while (b > a && static_cast<unsigned char>(text[b - 1]) <= ' ')
        --b;
    return text.substr(a, b - a);
}

} // namespace engine::launcher
