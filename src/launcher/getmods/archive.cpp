// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/getmods/archive.h"

#include "core/m_json.h"
#include "launcher/getmods/checked.h"
#include "launcher/getmods/http.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace engine::launcher {

namespace {

// The archive's folders with mods for DOOM and DOOM II (not its tools,
// demos, sources, nor other games' levels).
bool forDoom(const std::string& file)
{
    for (const char* top : {"levels/doom/", "levels/doom2/", "combos/", "themes/", "misc/"})
        if (file.compare(0, std::strlen(top), top) == 0)
            return file.size() > 4 && strcasecmp(file.c_str() + (file.size() - 4), ".zip") == 0 &&
                   file.find("..") == std::string::npos;
    return false;
}

ArchiveMod modOf(const JsonValue& j)
{
    ArchiveMod m;
    m.id = static_cast<int>(j.numberOr("id", 0));
    m.title = j.stringOr("title");
    m.author = j.stringOr("author");
    m.rating = j.numberOr("rating", 0);
    m.votes = static_cast<int>(j.numberOr("votes", 0));
    m.size = static_cast<std::int64_t>(j.numberOr("size", 0));
    return m;
}

} // namespace

std::string ArchiveMod::folder() const
{
    const std::size_t slash = file.rfind('/');
    std::string name = slash == std::string::npos ? file : file.substr(slash + 1);
    name.resize(std::min(name.size(), name.rfind('.')));
    std::string out;
    for (const char c : name)
        out += std::isalnum(static_cast<unsigned char>(c)) || std::strchr("-_!+()&' ", c) ? c : '_';
    return out.empty() ? "mod" : out;
}

std::vector<ArchiveMod> CheckedMods()
{
    std::vector<ArchiveMod> mods;
    JsonValue all;
    std::string error;
    if (!M_ParseJson(kCheckedMods, sizeof(kCheckedMods) - 1, all, error))
        return mods;
    mods.reserve(all.array.size());
    for (const JsonValue& j : all.array) {
        ArchiveMod m = modOf(j);
        m.about = j.stringOr("about");
        m.file = j.stringOr("file");
        m.year = static_cast<int>(j.numberOr("year", 0));
        m.checked = true;
        m.game = j.stringOr("game");
        m.maps = static_cast<int>(j.numberOr("maps", 0));
        m.sha1 = j.stringOr("sha1");
        if (const JsonValue& p = j["picture"]; p.array.size() >= 4) {
            const auto number = [&p](std::size_t i) {
                return static_cast<std::uint32_t>(p.array[i].number);
            };
            m.picture = {number(0), number(1), number(2), number(3)};
            if (p.array.size() > 4)
                m.picture.palette = number(4);
        }
        mods.push_back(std::move(m));
    }
    return mods;
}

std::string SearchTarget(const std::string& words)
{
    return "/idgames/api/api.php?action=search&type=title&sort=rating&dir=desc&out=json&query=" +
           UrlEncoded(words);
}

bool ReadSearch(const std::string& answer, const std::vector<ArchiveMod>& checked,
                std::vector<ArchiveMod>& found)
{
    found.clear();
    JsonValue j;
    std::string error;
    if (!M_ParseJson(answer.data(), answer.size(), j, error) || !j.isObject())
        return false;
    // (Nothing found: a "warning" and no files. One: not in an array.)
    const JsonValue& files = j["content"]["file"];
    const auto add = [&](const JsonValue& f) {
        ArchiveMod m = modOf(f);
        m.file = f.stringOr("dir") + f.stringOr("filename");
        if (!forDoom(m.file))
            return;
        const auto known = std::find_if(checked.begin(), checked.end(),
                                        [&m](const ArchiveMod& c) { return c.id == m.id; });
        if (known != checked.end()) {
            found.push_back(*known);
            return;
        }
        m.title = PlainText(m.title, 60);
        if (m.title.empty())
            m.title = m.folder();
        m.author = PlainText(m.author, 60);
        m.about = PlainText(f.stringOr("description"), 280);
        m.year = std::atoi(f.stringOr("date").c_str());
        found.push_back(std::move(m));
    };
    if (files.isObject())
        add(files);
    for (const JsonValue& f : files.array)
        add(f);
    return true;
}

std::string PlainText(const std::string& text, std::size_t most)
{
    std::string out;
    bool tag = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (tag) {
            tag = c != '>';
            continue;
        }
        if (c == '<') {
            tag = true;
            out += ' ';
        } else if (c == '&') {
            static constexpr struct
            {
                const char* name;
                char is;
            } kNamed[] = {{"&amp;", '&'}, {"&quot;", '"'}, {"&lt;", '<'},
                          {"&gt;", '>'},  {"&#39;", '\''}, {"&#039;", '\''}};
            bool known = false;
            for (const auto& n : kNamed)
                if (text.compare(i, std::strlen(n.name), n.name) == 0) {
                    out += n.is;
                    i += std::strlen(n.name) - 1;
                    known = true;
                    break;
                }
            if (!known)
                out += '&';
        } else if (c < 0x21) {
            out += ' ';
        } else if (c < 0x7f) {
            out += static_cast<char>(c);
        } else if (c == 0xe2 && i + 2 < text.size()) {
            // (UTF-8's curly quotes, dashes and dots.)
            const auto last = static_cast<unsigned char>(text[i + 2]);
            if (static_cast<unsigned char>(text[i + 1]) == 0x80)
                out += last == 0x98 || last == 0x99   ? "'"
                       : last == 0x9c || last == 0x9d ? "\""
                       : last == 0x93 || last == 0x94 ? "-"
                       : last == 0xa6                 ? "..."
                                                      : "";
            i += 2;
        }
    }
    // Word by word: one space between, e-mail addresses left out.
    std::string plain;
    for (std::size_t at = 0; at < out.size();) {
        const std::size_t from = out.find_first_not_of(' ', at);
        if (from == std::string::npos)
            break;
        const std::size_t end = std::min(out.find(' ', from), out.size());
        const std::string word = out.substr(from, end - from);
        at = end;
        const std::size_t mark = word.find('@');
        if (mark != std::string::npos && mark > 0 && word.find('.', mark) != std::string::npos)
            continue;
        if (plain.size() + word.size() + 1 > most)
            return plain + "...";
        plain += (plain.empty() ? "" : " ") + word;
    }
    return plain;
}

} // namespace engine::launcher
