// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/wad_reader.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <strings.h>

namespace engine::launcher {

namespace {

std::uint32_t le32(const unsigned char* p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}

} // namespace

WadReader::WadReader(const std::string& path)
{
    file_ = platform::fileSystem().open(path, platform::File::Mode::Read);
    unsigned char header[12];
    if (!file_ || !file_->readExact(header, sizeof(header)))
        return;
    const std::uint32_t count = le32(header + 4);
    if (count > 65536 || !file_->seek(le32(header + 8)))
        return;
    directory_.resize(static_cast<std::size_t>(count) * 16);
    if (!file_->readExact(directory_.data(), directory_.size()))
        directory_.clear();
}

std::string WadReader::identity(const std::string& path)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    unsigned char header[12];
    if (!file || !file->readExact(header, sizeof(header)))
        return {};
    return std::to_string(file->size()) + ":" + std::to_string(le32(header + 4)) + ":" +
           std::to_string(le32(header + 8));
}

std::uint32_t WadReader::musicHash() const
{
    std::uint32_t h = 2166136261u;
    bool any = false;
    for (std::size_t i = 0; i < directory_.size() / 16; ++i) {
        const unsigned char* d = &directory_[i * 16];
        if (strncasecmp(reinterpret_cast<const char*>(d + 8), "D_", 2) != 0)
            continue;
        any = true;
        for (int b = 4; b < 16; ++b) // size, name
            h = (h ^ static_cast<unsigned char>(std::toupper(d[b]))) * 16777619u;
    }
    return any ? h : 0;
}

std::uint32_t WadReader::fontHash()
{
    std::uint32_t h = 2166136261u;
    bool any = false;
    for (int c = 0; c < 64; ++c) {
        char name[9];
        std::snprintf(name, sizeof(name), "STCFN%.3d", c + 33);
        for (std::uint8_t byte : read(name)) {
            any = true;
            h = (h ^ byte) * 16777619u;
        }
        h = (h ^ static_cast<unsigned>(c)) * 16777619u;
    }
    return any ? h : 0;
}

std::vector<std::string> WadReader::names(const char* prefix) const
{
    std::vector<std::string> found;
    const std::size_t n = std::strlen(prefix);
    for (std::size_t i = 0; i < directory_.size() / 16; ++i) {
        const char* raw = reinterpret_cast<const char*>(&directory_[i * 16 + 8]);
        std::string name(raw, strnlen(raw, 8));
        for (char& c : name)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (name.compare(0, n, prefix) == 0 &&
            std::find(found.begin(), found.end(), name) == found.end())
            found.push_back(name);
    }
    return found;
}

std::size_t WadReader::size(const char* name) const
{
    for (std::size_t i = directory_.size() / 16; i-- > 0;)
        if (strncasecmp(reinterpret_cast<const char*>(&directory_[i * 16 + 8]), name, 8) == 0)
            return le32(&directory_[i * 16 + 4]);
    return 0;
}

std::vector<std::uint8_t> WadReader::read(const char* name)
{
    for (std::size_t i = directory_.size() / 16; i-- > 0;) {
        const unsigned char* d = &directory_[i * 16];
        if (strncasecmp(reinterpret_cast<const char*>(d + 8), name, 8) != 0)
            continue;
        std::vector<std::uint8_t> data(le32(d + 4));
        if (!file_->seek(le32(d)) || !file_->readExact(data.data(), data.size()))
            return {};
        return data;
    }
    return {};
}

} // namespace engine::launcher
