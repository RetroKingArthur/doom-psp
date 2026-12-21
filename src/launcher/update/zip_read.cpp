// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/update/zip_read.h"

#include <zlib.h>

#include <algorithm>
#include <vector>

namespace engine::launcher {

namespace {

constexpr std::uint32_t kMostEntries = 1000;
constexpr std::size_t kIn = 32 * 1024, kOut = 64 * 1024;

std::uint32_t le16(const unsigned char* p)
{
    return static_cast<std::uint32_t>(p[0] | p[1] << 8);
}

std::uint32_t le32(const unsigned char* p)
{
    return le16(p) | le16(p + 2) << 16;
}

struct Inflater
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

} // namespace

ZipReader::ZipReader(const std::string& path)
    : zip_(platform::fileSystem().open(path, platform::File::Mode::Read))
{
    if (!zip_) {
        fail("THE DOWNLOAD IS GONE");
        return;
    }
    const std::int64_t size = zip_->size();
    const std::int64_t tailSize = std::min<std::int64_t>(size, 22 + 65535);
    std::vector<unsigned char> tail(static_cast<std::size_t>(std::max<std::int64_t>(tailSize, 0)));
    if (size < 22 || !zip_->seek(size - tailSize) || !zip_->readExact(tail.data(), tail.size())) {
        fail("NOT A ZIP");
        return;
    }
    std::size_t end = tail.size() - 22;
    while (le32(&tail[end]) != 0x06054b50) {
        if (end == 0) {
            fail("NOT A ZIP");
            return;
        }
        --end;
    }
    const std::uint32_t count = le16(&tail[end + 10]);
    const std::uint32_t bytes = le32(&tail[end + 12]), where = le32(&tail[end + 16]);
    if (count > kMostEntries || static_cast<std::int64_t>(where) + bytes > size) {
        fail("THE ZIP IS DAMAGED");
        return;
    }
    std::vector<unsigned char> directory(bytes);
    if (!zip_->seek(where) || !zip_->readExact(directory.data(), directory.size())) {
        fail("THE ZIP IS DAMAGED");
        return;
    }
    std::size_t at = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (at + 46 > directory.size() || le32(&directory[at]) != 0x02014b50) {
            fail("THE ZIP IS DAMAGED");
            return;
        }
        const unsigned char* d = &directory[at];
        const std::size_t nameSize = le16(d + 28);
        at += 46 + nameSize + le16(d + 30) + le16(d + 32);
        if (at > directory.size()) {
            fail("THE ZIP IS DAMAGED");
            return;
        }
        ZipEntry e;
        e.path.assign(reinterpret_cast<const char*>(d + 46), nameSize);
        e.method = static_cast<int>(le16(d + 10));
        e.crc = le32(d + 16);
        e.packed = le32(d + 20);
        e.size = le32(d + 24);
        e.header = le32(d + 42);
        if (le16(d + 8) & 1) {
            fail("THE ZIP HAS A PASSWORD");
            return;
        }
        if (e.method != 0 && e.method != 8) {
            fail("PACKED IN A WAY THIS CANNOT READ");
            return;
        }
        entries_.push_back(std::move(e));
    }
    ok_ = true;
}

ZipReader::~ZipReader() = default;

bool ZipReader::fail(const std::string& why)
{
    error_ = why; // (ok_ stays: a file that could not be written leaves the ZIP readable)
    return false;
}

bool ZipReader::extract(const ZipEntry& e, const std::string& to)
{
    auto& files = platform::fileSystem();
    // Its data: after its local header (whose name and extra field may not
    // be the directory's lengths).
    unsigned char local[30];
    if (!zip_ || !zip_->seek(e.header) || !zip_->readExact(local, sizeof(local)) ||
        le32(local) != 0x04034b50)
        return fail("THE ZIP IS DAMAGED");
    if (!zip_->seek(static_cast<std::int64_t>(e.header) + 30 + le16(local + 26) + le16(local + 28)))
        return fail("THE ZIP IS DAMAGED");
    auto out = files.open(to, platform::File::Mode::Write);
    if (!out)
        return fail("THE MEMORY STICK TOOK NOTHING");
    const auto undo = [&](const std::string& why) {
        out.reset();
        files.remove(to);
        return fail(why);
    };
    std::vector<unsigned char> in(kIn), unpacked(kOut);
    std::uint32_t left = e.packed, written = 0;
    uLong crc = crc32(0, nullptr, 0);
    Inflater inflater;
    if (e.method == 8 && !inflater.ok)
        return undo("NO MEMORY TO UNPACK");
    bool ended = e.method == 0 && left == 0;
    while (!ended) {
        const auto n = static_cast<std::size_t>(std::min<std::uint32_t>(left, kIn));
        if (n > 0 && !zip_->readExact(in.data(), n))
            return undo("THE ZIP IS DAMAGED");
        left -= static_cast<std::uint32_t>(n);
        if (e.method == 0) {
            crc = crc32(crc, in.data(), static_cast<uInt>(n));
            if (out->write(in.data(), n) != n)
                return undo("THE MEMORY STICK TOOK NO MORE");
            written += static_cast<std::uint32_t>(n);
            ended = left == 0;
            continue;
        }
        inflater.z.next_in = in.data();
        inflater.z.avail_in = static_cast<uInt>(n);
        do {
            inflater.z.next_out = unpacked.data();
            inflater.z.avail_out = static_cast<uInt>(unpacked.size());
            const int r = inflate(&inflater.z, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END)
                return undo("THE ZIP IS DAMAGED");
            const std::size_t got = unpacked.size() - inflater.z.avail_out;
            written += static_cast<std::uint32_t>(got);
            if (written > e.size)
                return undo("THE ZIP IS DAMAGED");
            crc = crc32(crc, unpacked.data(), static_cast<uInt>(got));
            if (out->write(unpacked.data(), got) != got)
                return undo("THE MEMORY STICK TOOK NO MORE");
            if (r == Z_STREAM_END)
                ended = true;
        } while (!ended && inflater.z.avail_out == 0);
        if (!ended && left == 0)
            return undo("THE ZIP IS DAMAGED");
    }
    if (written != e.size || crc != e.crc)
        return undo("THE ZIP IS DAMAGED");
    return true;
}

} // namespace engine::launcher
