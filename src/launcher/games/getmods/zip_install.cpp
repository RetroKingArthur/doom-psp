// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/getmods/zip_install.h"

#include "game/d_catalog.h"
#include "sys/i_system.h"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <strings.h>

namespace engine::launcher {

namespace {

constexpr std::size_t kIn = 32 * 1024, kOut = 64 * 1024;
constexpr std::uint32_t kLargest = 120u * 1024 * 1024; // of all of it, unpacked
constexpr std::size_t kMostEntries = 4096, kNameMost = 60;
constexpr std::int64_t kSpareBytes = 4 * 1024 * 1024; // (for the game's own files)
constexpr std::uint32_t kDeflated = 8, kStored = 0;

std::uint32_t le16(const unsigned char* p)
{
    return p[0] | static_cast<std::uint32_t>(p[1]) << 8;
}
std::uint32_t le32(const unsigned char* p)
{
    return le16(p) | le16(p + 2) << 16;
}

bool endsWith(const std::string& s, const char* suffix)
{
    const std::size_t n = std::strlen(suffix);
    return s.size() > n && strcasecmp(s.c_str() + (s.size() - n), suffix) == 0;
}

bool isWad(const std::string& name)
{
    return endsWith(name, ".wad");
}
bool isPatch(const std::string& name)
{
    return endsWith(name, ".deh") || endsWith(name, ".bex");
}

// A file's own name out of a ZIP's path, as a Memory Stick takes it.
std::string cleanName(const std::string& path)
{
    const std::string last = path.substr(path.find_last_of("/\\") + 1);
    const std::size_t dot = last.rfind('.');
    std::string out;
    for (const char c : last.substr(0, dot)) {
        const auto u = static_cast<unsigned char>(c);
        out += u < 0x20 || u > 0x7e || std::strchr("<>:\"/\\|?*", c) ? '_' : c;
    }
    while (!out.empty() && (out.front() == '.' || out.front() == ' '))
        out.erase(0, 1);
    out.resize(std::min(out.size(), kNameMost));
    while (!out.empty() && (out.back() == '.' || out.back() == ' '))
        out.pop_back();
    return (out.empty() ? "file" : out) + last.substr(dot);
}

} // namespace

struct ZipInstall::Inflater
{
    z_stream z{};
    bool ok;
    Inflater() : ok(inflateInit2(&z, -MAX_WBITS) == Z_OK) {}
    ~Inflater()
    {
        if (ok)
            inflateEnd(&z);
    }
    Inflater(const Inflater&) = delete;
    Inflater& operator=(const Inflater&) = delete;
};

ZipInstall::ZipInstall(const std::string& zip, std::string folder, std::string title)
    : zip_(platform::fileSystem().open(zip, platform::File::Mode::Read)),
      folder_(platform::fileSystem().dataDirectory() + std::move(folder) + "/"),
      title_(std::move(title)), in_(kIn), unpacked_(kOut)
{
    if (!zip_)
        fail("THE DOWNLOAD IS GONE");
}

ZipInstall::~ZipInstall()
{
    if (state_ == State::Working)
        fail("STOPPED");
}

bool ZipInstall::fail(const std::string& why)
{
    if (state_ != State::Working)
        return false;
    state_ = State::Failed;
    error_ = why;
    undo();
    return false;
}

std::string ZipInstall::partOf(const Entry& e) const
{
    return folder_ + e.name + kPartSuffix;
}

void ZipInstall::undo()
{
    out_.reset();
    inflater_.reset();
    for (const Entry& e : entries_)
        platform::fileSystem().remove(partOf(e));
    if (made_)
        platform::fileSystem().remove(folder_); // (only if empty)
}

int ZipInstall::percent() const
{
    return total_ ? static_cast<int>(done_ * 100 / total_) : 0;
}

ZipInstall::State ZipInstall::step(std::uint32_t micros)
{
    auto& clock = platform::system();
    const std::uint64_t until = clock.microseconds() + micros;
    while (state_ == State::Working) {
        if (!directoryRead_) {
            directoryRead_ = readDirectory();
        } else if (at_ == entries_.size()) {
            if (finish())
                state_ = State::Done;
        } else if (!out_) {
            openNext();
        } else if (left_ > 0 || inflater_) {
            unpackSome();
        } else {
            closeEntry();
        }
        if (clock.microseconds() >= until)
            break;
    }
    return state_;
}

// The ZIP's directory, at its end: what there is to unpack.
bool ZipInstall::readDirectory()
{
    const std::int64_t size = zip_->size();
    const std::int64_t tailSize = std::min<std::int64_t>(size, 22 + 65535);
    std::vector<unsigned char> tail(static_cast<std::size_t>(std::max<std::int64_t>(tailSize, 0)));
    if (size < 22 || !zip_->seek(size - tailSize) || !zip_->readExact(tail.data(), tail.size()))
        return fail("NOT A ZIP");
    std::size_t end = tail.size() - 22;
    while (le32(&tail[end]) != 0x06054b50) {
        if (end == 0)
            return fail("NOT A ZIP");
        --end;
    }
    const std::uint32_t count = le16(&tail[end + 10]);
    const std::uint32_t bytes = le32(&tail[end + 12]), where = le32(&tail[end + 16]);
    if (count > kMostEntries || static_cast<std::int64_t>(where) + bytes > size)
        return fail("THE ZIP IS DAMAGED");
    std::vector<unsigned char> directory(bytes);
    if (!zip_->seek(where) || !zip_->readExact(directory.data(), directory.size()))
        return fail("THE ZIP IS DAMAGED");

    bool zdoom = false;
    std::size_t at = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (at + 46 > directory.size() || le32(&directory[at]) != 0x02014b50)
            return fail("THE ZIP IS DAMAGED");
        const unsigned char* d = &directory[at];
        const std::size_t nameSize = le16(d + 28);
        at += 46 + nameSize + le16(d + 30) + le16(d + 32);
        if (at > directory.size())
            return fail("THE ZIP IS DAMAGED");
        const std::string path(reinterpret_cast<const char*>(d + 46), nameSize);
        zdoom = zdoom || endsWith(path, ".pk3") || endsWith(path, ".ipk3") ||
                endsWith(path, ".pk7") || endsWith(path, ".pkz");
        if (path.compare(0, 9, "__MACOSX/") == 0 ||
            !(isWad(path) || isPatch(path) || endsWith(path, ".txt")))
            continue;
        Entry e;
        e.name = cleanName(path);
        e.method = static_cast<int>(le16(d + 10));
        e.crc = le32(d + 16);
        e.packed = le32(d + 20);
        e.size = le32(d + 24);
        e.header = le32(d + 42);
        if (le16(d + 8) & 1)
            return fail("THE ZIP HAS A PASSWORD");
        if (e.method != static_cast<int>(kDeflated) && e.method != static_cast<int>(kStored))
            return fail("PACKED IN A WAY THIS CANNOT READ");
        // (One name twice, from two folders of the ZIP: the first.)
        if (std::any_of(entries_.begin(), entries_.end(), [&e](const Entry& other) {
                return strcasecmp(other.name.c_str(), e.name.c_str()) == 0;
            }))
            continue;
        total_ += e.size;
        if (total_ > kLargest)
            return fail("TOO BIG FOR THE PSP");
        entries_.push_back(std::move(e));
    }
    const auto any = [this](bool (*kind)(const std::string&)) {
        return std::any_of(entries_.begin(), entries_.end(),
                           [kind](const Entry& e) { return kind(e.name); });
    };
    if (!any(isWad) && !any(isPatch)) {
        entries_.clear();
        return fail(zdoom ? "MADE FOR GZDOOM: NOT FOR THE PSP" : "NO WAD IN IT");
    }
    if (!any(isWad))
        for (Entry& e : entries_)
            if (isPatch(e.name)) {
                e.wrapped = true;
                e.name = e.name.substr(0, e.name.size() - 4) + ".wad";
            }
    auto& files = platform::fileSystem();
    if (const std::int64_t free = files.freeBytes(folder_);
        free >= 0 && static_cast<std::int64_t>(total_) + kSpareBytes > free)
        return fail("NOT ENOUGH SPACE ON THE MEMORY STICK");
    made_ = !files.exists(folder_);
    if (made_ && !files.makeDirectory(folder_))
        return fail("THE MEMORY STICK DID NOT TAKE IT");
    return true;
}

bool ZipInstall::openNext()
{
    const Entry& e = entries_[at_];
    unsigned char header[30];
    if (!zip_->seek(e.header) || !zip_->readExact(header, sizeof(header)) ||
        le32(header) != 0x04034b50 ||
        !zip_->seek(static_cast<std::int64_t>(e.header) + 30 + le16(header + 26) +
                    le16(header + 28)))
        return fail("THE ZIP IS DAMAGED");
    out_ = platform::fileSystem().open(partOf(e), platform::File::Mode::Write);
    if (!out_)
        return fail("THE MEMORY STICK DID NOT TAKE IT");
    if (e.wrapped) {
        unsigned char wad[12] = {'P', 'W', 'A', 'D', 1, 0, 0, 0};
        const std::uint32_t table = 12 + e.size;
        for (int i = 0; i < 4; ++i)
            wad[8 + i] = static_cast<unsigned char>(table >> (8 * i));
        if (out_->write(wad, sizeof(wad)) != sizeof(wad))
            return fail("THE MEMORY STICK TOOK NO MORE");
    }
    left_ = e.packed;
    written_ = 0;
    crc_ = static_cast<std::uint32_t>(crc32(0, nullptr, 0));
    if (e.method == static_cast<int>(kDeflated)) {
        inflater_ = std::make_unique<Inflater>();
        if (!inflater_->ok)
            return fail("OUT OF MEMORY");
    }
    return true;
}

bool ZipInstall::put(const char* data, std::size_t size)
{
    const Entry& e = entries_[at_];
    if (size > e.size - written_) // (more than its directory said)
        return fail("THE ZIP IS DAMAGED");
    if (size > 0 && out_->write(data, size) != size)
        return fail("THE MEMORY STICK TOOK NO MORE");
    crc_ = static_cast<std::uint32_t>(
        crc32(crc_, reinterpret_cast<const Bytef*>(data), static_cast<uInt>(size)));
    written_ += static_cast<std::uint32_t>(size);
    done_ += size;
    return true;
}

bool ZipInstall::unpackSome()
{
    if (!inflater_) {
        const std::size_t n = std::min<std::size_t>(left_, in_.size());
        if (!zip_->readExact(in_.data(), n))
            return fail("THE ZIP IS DAMAGED");
        left_ -= static_cast<std::uint32_t>(n);
        return put(in_.data(), n);
    }
    z_stream& z = inflater_->z;
    if (z.avail_in == 0 && left_ > 0) {
        const std::size_t n = std::min<std::size_t>(left_, in_.size());
        if (!zip_->readExact(in_.data(), n))
            return fail("THE ZIP IS DAMAGED");
        left_ -= static_cast<std::uint32_t>(n);
        z.next_in = reinterpret_cast<Bytef*>(in_.data());
        z.avail_in = static_cast<uInt>(n);
    }
    z.next_out = reinterpret_cast<Bytef*>(unpacked_.data());
    z.avail_out = static_cast<uInt>(unpacked_.size());
    const int result = inflate(&z, Z_NO_FLUSH);
    const std::size_t made = unpacked_.size() - z.avail_out;
    if (result != Z_OK && result != Z_STREAM_END)
        return fail("THE ZIP IS DAMAGED");
    if (result == Z_OK && made == 0 && z.avail_in == 0 && left_ == 0)
        return fail("THE ZIP IS DAMAGED"); // (its end missing)
    if (!put(unpacked_.data(), made))
        return false;
    if (result == Z_STREAM_END) {
        inflater_.reset();
        left_ = 0;
    }
    return true;
}

bool ZipInstall::closeEntry()
{
    const Entry& e = entries_[at_];
    if (written_ != e.size || crc_ != e.crc)
        return fail("THE ZIP IS DAMAGED");
    if (e.wrapped) {
        unsigned char entry[16] = {12};
        for (int i = 0; i < 4; ++i)
            entry[4 + i] = static_cast<unsigned char>(e.size >> (8 * i));
        std::memcpy(entry + 8, "DEHACKED", 8);
        if (out_->write(entry, sizeof(entry)) != sizeof(entry))
            return fail("THE MEMORY STICK TOOK NO MORE");
    }
    out_.reset();
    ++at_;
    return true;
}

// All unpacked: looked at as the launcher will, then given their names.
bool ZipInstall::finish()
{
    auto& files = platform::fileSystem();
    int wads = 0, zdoom = 0;
    for (const Entry& e : entries_) {
        if (!isWad(e.name))
            continue;
        const WadScan w = D_ScanWad(partOf(e));
        if (!w.valid)
            continue;
        if (w.iwad)
            return fail("A WHOLE GAME, NOT A MOD");
        ++wads;
        zdoom += w.zdoom || (w.decorate && !w.dehacked) ? 1 : 0;
    }
    if (wads == 0)
        return fail("ITS WAD IS NOT ONE DOOM READS");
    if (zdoom == wads)
        return fail("MADE FOR GZDOOM: NOT FOR THE PSP");
    zip_.reset();
    bool info = false;
    for (const Entry& e : entries_) {
        files.remove(folder_ + e.name); // (an older one)
        if (!files.rename(partOf(e), folder_ + e.name))
            return fail("THE MEMORY STICK DID NOT KEEP IT");
        info = info || strcasecmp(e.name.c_str(), "doompsp.txt") == 0;
    }
    if (!info && !title_.empty()) {
        // (The launcher's name for it: else its folder's, "btsx_e1".)
        const std::string text = "title = " + title_ + "\n";
        if (auto out = files.open(folder_ + "doompsp.txt", platform::File::Mode::Write))
            out->write(text.data(), text.size());
    }
    I_Printf("get mods: %s (%d files)\n", folder_.c_str(), static_cast<int>(entries_.size()));
    return true;
}

} // namespace engine::launcher
