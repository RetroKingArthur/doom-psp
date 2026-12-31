// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/getmods/archive.h"

#include "core/m_json.h"
#include "launcher/games/getmods/checked.h"
#include "launcher/games/getmods/http.h"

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

bool ArchiveHasLevels(const ArchiveMod& mod)
{
    return mod.file.compare(0, 5, "misc/") != 0;
}

bool ArchiveHasGameplay(const ArchiveMod& mod)
{
    return mod.file.compare(0, 7, "levels/") != 0;
}

std::vector<ArchiveMod> Filtered(const std::vector<ArchiveMod>& mods, const ModFilter& filter,
                                 const std::function<bool(const ArchiveMod&)>& isHere)
{
    static constexpr int kFewest[] = {0, 1, 2, 9, 21}, kMost[] = {9999, 1, 8, 20, 9999};
    std::vector<ArchiveMod> out;
    for (const ArchiveMod& m : mods) {
        const bool game = filter.game == 0 || (m.game == "doom2") == (filter.game == 2);
        const bool length = m.maps >= kFewest[filter.length] && m.maps <= kMost[filter.length];
        // (Any later than the last decade named: with it.)
        const int decade = std::min(m.year / 10 - 198, 3);
        const bool years = filter.years == 0 || decade == filter.years;
        if (game && length && years && filter.shows(ArchiveHasLevels(m), ArchiveHasGameplay(m)) &&
            (filter.show == 0 || !isHere(m)))
            out.push_back(m);
    }
    if (filter.sort != 0)
        std::stable_sort(out.begin(), out.end(),
                         [&filter](const ArchiveMod& a, const ArchiveMod& b) {
                             return filter.sort == 1   ? a.year > b.year
                                    : filter.sort == 2 ? a.votes > b.votes
                                                       : a.size < b.size;
                         });
    return out;
}

std::string SearchTarget(const std::string& words, const char* field)
{
    return std::string("/idgames/api/api.php?action=search&type=") + field +
           "&sort=rating&dir=desc&out=json&query=" + UrlEncoded(words);
}

std::string DetailsTarget(int id)
{
    return "/idgames/api/api.php?action=get&out=json&id=" + std::to_string(id);
}

bool ReadDetails(const std::string& answer, ModDetails& details)
{
    constexpr std::size_t kMost = 150, kTextMost = 600;
    std::vector<Review>& reviews = details.reviews;
    reviews.clear();
    details.readme.clear();
    JsonValue j;
    std::string error;
    if (!M_ParseJson(answer.data(), answer.size(), j, error) || !j.isObject() ||
        !j["content"].isObject())
        return false;
    details.readme = Paragraphs(j["content"].stringOr("textfile"));
    // (None: null. One: not in an array. The archive has the oldest first.)
    const JsonValue& all = j["content"]["reviews"]["review"];
    const auto add = [&reviews](const JsonValue& from) {
        Review review;
        review.text = PlainText(from.stringOr("text"), kTextMost);
        review.name = PlainText(from.stringOr("username"), 24);
        review.vote = std::clamp(static_cast<int>(from.numberOr("vote", 0)), 0, 5);
        if (!review.text.empty())
            reviews.push_back(std::move(review));
    };
    if (all.isObject())
        add(all);
    for (auto review = all.array.rbegin(); review != all.array.rend() && reviews.size() < kMost;
         ++review)
        add(*review);
    return true;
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

static constexpr char kKeptDetails[] = "# GET MODS: reviews and readme 1";

std::string PackDetails(const ModDetails& details)
{
    // (No text of them holds a tab or a line's end: PlainText.)
    std::string out = std::string(kKeptDetails) + "\n";
    for (const Review& r : details.reviews)
        out += "R\t" + std::to_string(r.vote) + "\t" + r.name + "\t" + r.text + "\n";
    for (const std::string& paragraph : details.readme)
        out += "P\t" + paragraph + "\n";
    return out + "END\n";
}

bool UnpackDetails(const std::string& text, ModDetails& details)
{
    details = {};
    bool first = true;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            return false;
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        if (first) {
            if (line != kKeptDetails)
                return false;
            first = false;
        } else if (line == "END") {
            return true;
        } else if (line.compare(0, 2, "P\t") == 0) {
            details.readme.push_back(line.substr(2));
        } else if (line.compare(0, 2, "R\t") == 0) {
            const std::size_t name = line.find('\t', 2);
            const std::size_t said = name == std::string::npos ? name : line.find('\t', name + 1);
            if (said == std::string::npos)
                return false;
            Review review;
            review.vote = std::clamp(std::atoi(line.c_str() + 2), 0, 5);
            review.name = line.substr(name + 1, said - name - 1);
            review.text = line.substr(said + 1);
            details.reviews.push_back(std::move(review));
        }
    }
    return false; // (cut short)
}

std::vector<std::string> Paragraphs(const std::string& text)
{
    constexpr std::size_t kMost = 24 * 1024, kFull = 50, kKeyMost = 34;
    std::vector<std::string> out;
    bool goesOn = false; // the line before was full: this one belongs to it
    for (std::size_t at = 0; at < std::min(text.size(), kMost);) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string raw = text.substr(at, end - at);
        at = end + 1;
        // (A rule: nothing to read in it.)
        if (std::none_of(raw.begin(), raw.end(),
                         [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; })) {
            if (!out.empty() && !out.back().empty())
                out.emplace_back();
            goesOn = false;
            continue;
        }
        std::string line = PlainText(raw, kMost);
        const std::size_t from = raw.find_first_not_of(" \t");
        const std::size_t colon = raw.find(':');
        const bool key = from == 0 && colon != std::string::npos && colon < kKeyMost &&
                         colon + 1 < raw.size() && raw[colon + 1] == ' ';
        if (key)
            if (const std::size_t gap = line.find(" :"); gap != std::string::npos)
                line.erase(gap, 1);
        // (Its author's address, left out: nothing after the colon.)
        if (key && !line.empty() && line.back() == ':' && raw.find('@') != std::string::npos)
            line.clear();
        if (goesOn && !key && !out.empty() && !out.back().empty())
            out.back() += " " + line;
        else if (!line.empty())
            out.push_back(line);
        // (By its end's column: a value's lines stand far to the right.)
        goesOn = raw.find_last_not_of(" \t\r") >= kFull;
    }
    while (!out.empty() && out.back().empty())
        out.pop_back();
    return out;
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
