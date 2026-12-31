// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/model/text.h"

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

std::vector<std::vector<std::string>> tabbedLines(const std::string& text)
{
    std::vector<std::vector<std::string>> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::vector<std::string> fields;
        for (std::size_t from = start; from <= end;) {
            std::size_t tab = text.find('\t', from);
            if (tab == std::string::npos || tab > end)
                tab = end;
            fields.push_back(trimmed(text.substr(from, tab - from)));
            from = tab + 1;
        }
        start = end + 1;
        if (fields.size() > 1 || !fields[0].empty())
            lines.push_back(std::move(fields));
    }
    return lines;
}

} // namespace engine::launcher
