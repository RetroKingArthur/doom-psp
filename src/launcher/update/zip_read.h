// SPDX-License-Identifier: GPL-2.0-or-later
//
// UPDATE: a release's ZIP read: its files listed, one written out whole
// where it is wanted (inflated as it goes, never all of it in memory),
// checked by its CRC-32.
//
#pragma once

#include "platform/Platform.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

struct ZipEntry
{
    std::string path; // as in the ZIP ("PSP/GAME/DOOM/EBOOT.PBP"; a folder's ends with '/')
    std::uint32_t crc = 0, packed = 0, size = 0, header = 0;
    int method = 0; // 0 stored, 8 deflated
};

class ZipReader
{
public:
    // False from ok(), with error(): not a ZIP, damaged, or packed in a way
    // this cannot read (a password, another method).
    explicit ZipReader(const std::string& path);
    ~ZipReader();
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }
    const std::vector<ZipEntry>& entries() const { return entries_; }

    // `e` written to `to` (made anew); false, with error() and nothing of it
    // left: a write that failed, its data damaged.
    bool extract(const ZipEntry& e, const std::string& to);

private:
    bool fail(const std::string& why);

    std::unique_ptr<platform::File> zip_;
    std::vector<ZipEntry> entries_;
    bool ok_ = false;
    std::string error_;
};

} // namespace engine::launcher
