// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/update/install.h"

#include "launcher/update/zip_read.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <strings.h>
#include <vector>

namespace engine::launcher {

namespace {

// The program in a release's ZIP (extracted at a Memory Stick's top).
constexpr char kProgramIn[] = "PSP/GAME/DOOM/";

std::uint32_t le32(const std::string& s, std::size_t at)
{
    const auto* p = reinterpret_cast<const unsigned char*>(s.data() + at);
    return static_cast<std::uint32_t>(p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24);
}

std::uint32_t le16(const std::string& s, std::size_t at)
{
    const auto* p = reinterpret_cast<const unsigned char*>(s.data() + at);
    return static_cast<std::uint32_t>(p[0] | p[1] << 8);
}

void put32(std::string& s, std::size_t at, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        s[at + static_cast<std::size_t>(i)] = static_cast<char>(v >> (8 * i));
}

// A PBP's sections (its header's eight offsets: PARAM.SFO first); false:
// not a PBP, or its PARAM.SFO not all in `pbp`.
bool sections(const std::string& pbp, std::uint32_t (&at)[8])
{
    if (pbp.size() < 40 || pbp.compare(0, 4, std::string("\0PBP", 4)) != 0)
        return false;
    for (std::size_t i = 0; i < 8; ++i)
        at[i] = le32(pbp, 8 + 4 * i);
    return at[0] + 20 <= at[1] && at[1] <= pbp.size() &&
           pbp.compare(at[0], 4, std::string("\0PSF", 4)) == 0;
}

// The PSP's longest title (and its field's size, its NUL included).
constexpr std::uint32_t kTitleField = 128;

std::string readAll(const std::string& path, std::size_t most)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return {};
    std::string text(static_cast<std::size_t>(std::min<std::int64_t>(
                         std::max<std::int64_t>(0, file->size()), static_cast<std::int64_t>(most))),
                     '\0');
    text.resize(file->read(text.data(), text.size()));
    return text;
}

// `from` copied to `to`, its title made `title` (where it is a PBP).
bool copyRetitled(const std::string& from, const std::string& to, const std::string& title)
{
    auto& files = platform::fileSystem();
    auto in = files.open(from, platform::File::Mode::Read);
    auto out = files.open(to, platform::File::Mode::Write);
    if (!in || !out)
        return false;
    // Its header and PARAM.SFO first, retitled; the rest as it is.
    std::string head(64 * 1024, '\0');
    head.resize(in->read(head.data(), head.size()));
    std::string retitled;
    if (RetitlePbp(head, title, retitled))
        head = std::move(retitled);
    bool ok = out->write(head.data(), head.size()) == head.size();
    std::vector<char> block(64 * 1024);
    for (std::size_t n; ok && (n = in->read(block.data(), block.size())) > 0;)
        ok = out->write(block.data(), n) == n;
    out.reset();
    if (!ok)
        files.remove(to);
    return ok;
}

// `path`'s folders made, from `root` on ("WADS/SOUNDFONTS/x" in root).
void makeFolders(const std::string& root, const std::string& path)
{
    for (std::size_t slash = path.find('/'); slash != std::string::npos;
         slash = path.find('/', slash + 1))
        platform::fileSystem().makeDirectory(root + path.substr(0, slash));
}

// Steps 2 and 3: folder's EBOOT.NEW (checked) put in place of its
// EBOOT.PBP, that one kept (PreviousFolder) under another title; false,
// with `error`: EBOOT.NEW gone, EBOOT.PBP as it was.
bool putInPlace(const std::string& folder, const std::string& running, std::string& error)
{
    auto& files = platform::fileSystem();
    const std::string current = folder + "EBOOT.PBP", next = folder + "EBOOT.NEW",
                      old = folder + "EBOOT.OLD";
    // 2. The running one kept, under another title.
    const std::string previous = PreviousFolder(folder);
    files.makeDirectory(previous);
    const std::string title = PbpTitle(readAll(current, 64 * 1024));
    if (files.exists(current) && !copyRetitled(current, previous + "EBOOT.PBP",
                                               (title.empty() ? std::string("DOOM") : title) +
                                                   " (" + running + ", PREVIOUS)")) {
        files.remove(next);
        error = "THE OLD ONE COULD NOT BE KEPT";
        return false;
    }
    // 3. In its place.
    files.remove(old);
    if (files.exists(current) && !files.rename(current, old)) {
        files.remove(next);
        error = "THE MEMORY STICK WOULD NOT CHANGE IT";
        return false;
    }
    if (!files.rename(next, current)) {
        files.rename(old, current);
        files.remove(next);
        error = "THE MEMORY STICK WOULD NOT CHANGE IT";
        return false;
    }
    files.remove(old);
    return true;
}

// Room for a program of `size` and the kept one (and a little more).
bool roomFor(const std::string& folder, std::int64_t size, std::string& error)
{
    auto& files = platform::fileSystem();
    const std::int64_t room = files.freeBytes(folder);
    const std::int64_t need =
        size + std::max<std::int64_t>(files.fileSize(folder + "EBOOT.PBP"), 0) + (1 << 20);
    if (room >= 0 && room < need) {
        error = "NOT ENOUGH ROOM ON THE MEMORY STICK (" + std::to_string(need >> 20) + " MB)";
        return false;
    }
    return true;
}

} // namespace

std::string PreviousFolder(const std::string& folder)
{
    std::string f = folder;
    while (!f.empty() && f.back() == '/')
        f.pop_back();
    return f + "_PREV/";
}

bool RetitlePbp(const std::string& pbp, const std::string& title, std::string& out)
{
    std::uint32_t at[8];
    if (!sections(pbp, at))
        return false;
    const std::string sfo = pbp.substr(at[0], at[1] - at[0]);
    const std::uint32_t keys = le32(sfo, 8), data = le32(sfo, 12), count = le32(sfo, 16);
    if (keys > data || data > sfo.size() || 20 + static_cast<std::size_t>(count) * 16 > keys)
        return false;
    // The PARAM.SFO again: its entries and keys as they were, their data
    // laid out anew (the title's in a field of kTitleField).
    std::string entries = sfo.substr(20, static_cast<std::size_t>(count) * 16);
    std::string values;
    bool titled = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t e = static_cast<std::size_t>(i) * 16;
        const std::size_t key = keys + le16(entries, e);
        const std::uint32_t most = le32(entries, e + 8), from = data + le32(entries, e + 12);
        if (key >= data || from + most > sfo.size())
            return false;
        put32(entries, e + 12, static_cast<std::uint32_t>(values.size()));
        if (sfo.compare(key, 6, std::string("TITLE\0", 6)) == 0) {
            const std::string text = title.substr(0, kTitleField - 1);
            const std::uint32_t field = std::max(most, kTitleField);
            put32(entries, e + 4, static_cast<std::uint32_t>(text.size() + 1));
            put32(entries, e + 8, field);
            values += text;
            values += std::string(field - text.size(), '\0');
            titled = true;
        } else {
            values += sfo.substr(from, most);
        }
    }
    if (!titled)
        return false;
    std::string made = sfo.substr(0, 20) + entries + sfo.substr(keys, data - keys) + values;
    // Grown by whole 64 bytes: the sections after it as aligned as before.
    const std::size_t old = sfo.size();
    while (made.size() < old || (made.size() - old) % 64 != 0)
        made += '\0';
    const auto grown = static_cast<std::uint32_t>(made.size() - old);
    std::string head = pbp.substr(0, at[0]);
    for (std::size_t i = 1; i < 8; ++i)
        put32(head, 8 + 4 * i, at[i] + grown);
    out = head + made + pbp.substr(at[1]);
    return true;
}

std::string PbpTitle(const std::string& pbp)
{
    std::uint32_t at[8];
    if (!sections(pbp, at))
        return {};
    const std::string sfo = pbp.substr(at[0], at[1] - at[0]);
    const std::uint32_t keys = le32(sfo, 8), data = le32(sfo, 12), count = le32(sfo, 16);
    for (std::uint32_t i = 0; i < count && 20 + (i + 1) * 16 <= sfo.size(); ++i) {
        const std::size_t e = 20 + static_cast<std::size_t>(i) * 16;
        const std::size_t key = keys + le16(sfo, e);
        const std::size_t from = data + le32(sfo, e + 12);
        if (key + 6 <= sfo.size() && sfo.compare(key, 6, std::string("TITLE\0", 6)) == 0 &&
            from < sfo.size())
            return {sfo.c_str() + from};
    }
    return {};
}

bool InstallRelease(const std::string& zip, const std::string& folder, const std::string& running,
                    std::string& error)
{
    auto& files = platform::fileSystem();
    // (Held in a pointer: closed before the ZIP is deleted, which the PSP
    // does not do to an open file.)
    auto reader = std::make_unique<ZipReader>(zip);
    if (!reader->ok()) {
        error = reader->error();
        return false;
    }
    const ZipEntry* program = nullptr;
    for (const ZipEntry& e : reader->entries())
        if (strcasecmp(e.path.c_str(), (std::string(kProgramIn) + "EBOOT.PBP").c_str()) == 0)
            program = &e;
    if (!program) {
        error = "NO PROGRAM IN THE ZIP";
        return false;
    }
    const std::string next = folder + "EBOOT.NEW";
    if (!roomFor(folder, static_cast<std::int64_t>(program->size), error))
        return false;
    // 1. Unpacked beside it, and a PSP program.
    files.remove(next);
    if (!reader->extract(*program, next)) {
        error = reader->error();
        return false;
    }
    if (readAll(next, 4) != std::string("\0PBP", 4)) {
        files.remove(next);
        error = "THE NEW ONE IS NOT A PSP PROGRAM";
        return false;
    }
    if (!putInPlace(folder, running, error))
        return false;
    // 4. Its other files, where there are none yet.
    for (const ZipEntry& e : reader->entries()) {
        if (&e == program || e.path.empty() || e.path.back() == '/' ||
            strncasecmp(e.path.c_str(), kProgramIn, sizeof(kProgramIn) - 1) != 0)
            continue;
        const std::string relative = e.path.substr(sizeof(kProgramIn) - 1);
        if (relative.find("..") != std::string::npos || files.exists(folder + relative))
            continue;
        makeFolders(folder, relative);
        if (!reader->extract(e, folder + relative))
            I_Printf("update: %s not put in: %s\n", relative.c_str(), reader->error().c_str());
    }
    // 5. Done with.
    reader.reset();
    files.remove(zip);
    I_Printf("update: installed into %s, the one before kept in %s\n", folder.c_str(),
             PreviousFolder(folder).c_str());
    return true;
}

bool InstallProgram(const std::string& eboot, const std::string& folder, const std::string& running,
                    std::string& error)
{
    auto& files = platform::fileSystem();
    if (readAll(eboot, 4) != std::string("\0PBP", 4)) {
        files.remove(eboot);
        error = "THE NEW ONE IS NOT A PSP PROGRAM";
        return false;
    }
    if (!roomFor(folder, files.fileSize(eboot), error))
        return false;
    // 1. Beside the running one (moved there: the same Memory Stick).
    const std::string next = folder + "EBOOT.NEW";
    files.remove(next);
    if (!files.rename(eboot, next)) {
        files.remove(eboot);
        error = "THE MEMORY STICK WOULD NOT MOVE IT";
        return false;
    }
    if (!putInPlace(folder, running, error))
        return false;
    I_Printf("update: installed into %s, the one before kept in %s\n", folder.c_str(),
             PreviousFolder(folder).c_str());
    return true;
}

} // namespace engine::launcher
