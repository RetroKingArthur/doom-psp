// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/update/install.h"

#include "launcher/update/zip_read.h"
#include "platform/Platform.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cstring>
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

// A PBP's PARAM.SFO's TITLE: where its data is, how long it is now and at
// most, and where its length is kept; false: none.
struct TitleField
{
    std::size_t data = 0, lengthAt = 0;
    std::uint32_t length = 0, most = 0;
};

bool titleField(const std::string& pbp, TitleField& out)
{
    if (pbp.size() < 40 || pbp.compare(0, 4, std::string("\0PBP", 4)) != 0)
        return false;
    const std::size_t sfo = le32(pbp, 8), sfoEnd = le32(pbp, 12);
    if (sfo + 20 > sfoEnd || sfoEnd > pbp.size() || pbp.compare(sfo, 4, std::string("\0PSF", 4)))
        return false;
    const std::size_t keys = sfo + le32(pbp, sfo + 8), data = sfo + le32(pbp, sfo + 12);
    const std::uint32_t count = le32(pbp, sfo + 16);
    for (std::uint32_t i = 0; i < count && sfo + 20 + (i + 1) * 16 <= sfoEnd; ++i) {
        const std::size_t entry = sfo + 20 + i * 16;
        const std::size_t key = keys + le16(pbp, entry);
        if (key + 6 > sfoEnd || pbp.compare(key, 6, std::string("TITLE\0", 6)) != 0)
            continue;
        out.lengthAt = entry + 4;
        out.length = le32(pbp, entry + 4);
        out.most = le32(pbp, entry + 8);
        out.data = data + le32(pbp, entry + 12);
        return out.data + out.most <= sfoEnd && out.length <= out.most;
    }
    return false;
}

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
    SetPbpTitle(head, title);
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

} // namespace

std::string PreviousFolder(const std::string& folder)
{
    std::string f = folder;
    while (!f.empty() && f.back() == '/')
        f.pop_back();
    return f + "_PREV/";
}

bool SetPbpTitle(std::string& pbp, const std::string& title)
{
    TitleField t;
    if (!titleField(pbp, t) || t.most == 0)
        return false;
    const std::string text = title.substr(0, t.most - 1); // (with its NUL)
    std::memset(&pbp[t.data], 0, t.most);
    std::memcpy(&pbp[t.data], text.data(), text.size());
    put32(pbp, t.lengthAt, static_cast<std::uint32_t>(text.size() + 1));
    return true;
}

std::string PbpTitle(const std::string& pbp)
{
    TitleField t;
    if (!titleField(pbp, t) || t.length == 0)
        return {};
    return {pbp.c_str() + t.data};
}

bool InstallRelease(const std::string& zip, const std::string& folder, const std::string& running,
                    std::string& error)
{
    auto& files = platform::fileSystem();
    ZipReader reader(zip);
    if (!reader.ok()) {
        error = reader.error();
        return false;
    }
    const ZipEntry* program = nullptr;
    for (const ZipEntry& e : reader.entries())
        if (strcasecmp(e.path.c_str(), (std::string(kProgramIn) + "EBOOT.PBP").c_str()) == 0)
            program = &e;
    if (!program) {
        error = "NO PROGRAM IN THE ZIP";
        return false;
    }
    const std::string current = folder + "EBOOT.PBP", next = folder + "EBOOT.NEW",
                      old = folder + "EBOOT.OLD";
    // Room for the new one and the kept one (and a little more).
    const std::int64_t room = files.freeBytes(folder);
    const std::int64_t need = static_cast<std::int64_t>(program->size) +
                              std::max<std::int64_t>(files.fileSize(current), 0) + (1 << 20);
    if (room >= 0 && room < need) {
        error = "NOT ENOUGH ROOM ON THE MEMORY STICK (" + std::to_string(need >> 20) + " MB)";
        return false;
    }
    // 1. Unpacked beside it, and a PSP program.
    files.remove(next);
    if (!reader.extract(*program, next)) {
        error = reader.error();
        return false;
    }
    if (readAll(next, 4) != std::string("\0PBP", 4)) {
        files.remove(next);
        error = "THE NEW ONE IS NOT A PSP PROGRAM";
        return false;
    }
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
    // 4. Its other files, where there are none yet.
    for (const ZipEntry& e : reader.entries()) {
        if (&e == program || e.path.empty() || e.path.back() == '/' ||
            strncasecmp(e.path.c_str(), kProgramIn, sizeof(kProgramIn) - 1) != 0)
            continue;
        const std::string relative = e.path.substr(sizeof(kProgramIn) - 1);
        if (relative.find("..") != std::string::npos || files.exists(folder + relative))
            continue;
        makeFolders(folder, relative);
        if (!reader.extract(e, folder + relative))
            I_Printf("update: %s not put in: %s\n", relative.c_str(), reader.error().c_str());
    }
    // 5. Done with.
    files.remove(zip);
    I_Printf("update: installed into %s, the one before kept in %s\n", folder.c_str(),
             previous.c_str());
    return true;
}

} // namespace engine::launcher
