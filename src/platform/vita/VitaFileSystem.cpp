// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaFileSystem.h"

#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

#include <cstdio>

namespace vita {

namespace {

// Reads in pieces this big: each call to the memory card costs, a WAD's
// lumps are many and small.
constexpr std::size_t kReadBuffer = 64 * 1024;

class StdFile final : public platform::File
{
public:
    explicit StdFile(std::FILE* f) : f_(f) {}
    ~StdFile() override { std::fclose(f_); }
    StdFile(const StdFile&) = delete;
    StdFile& operator=(const StdFile&) = delete;

    std::size_t read(void* dst, std::size_t bytes) override
    {
        return std::fread(dst, 1, bytes, f_);
    }
    std::size_t write(const void* src, std::size_t bytes) override
    {
        return std::fwrite(src, 1, bytes, f_);
    }
    bool seek(std::int64_t offset, Origin origin) override
    {
        const int whence = origin == Origin::Begin     ? SEEK_SET
                           : origin == Origin::Current ? SEEK_CUR
                                                       : SEEK_END;
        return std::fseek(f_, static_cast<long>(offset), whence) == 0;
    }
    std::int64_t tell() const override { return std::ftell(f_); }
    std::int64_t size() const override
    {
        const long at = std::ftell(f_);
        std::fseek(f_, 0, SEEK_END);
        const long end = std::ftell(f_);
        std::fseek(f_, at, SEEK_SET);
        return end;
    }

private:
    std::FILE* f_;
};

} // namespace

VitaFileSystem::VitaFileSystem()
{
    // (The installation makes the rest.)
    makeDirectory("ux0:data/");
    makeDirectory(programDir_);
}

std::unique_ptr<platform::File> VitaFileSystem::open(const std::string& path,
                                                     platform::File::Mode mode)
{
    const bool reading = mode == platform::File::Mode::Read;
    std::FILE* f = std::fopen(path.c_str(), reading ? "rb" : "wb");
    if (!f)
        return nullptr;
    std::setvbuf(f, nullptr, _IOFBF, kReadBuffer);
    return std::make_unique<StdFile>(f);
}

bool VitaFileSystem::exists(const std::string& path)
{
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0;
}

std::int64_t VitaFileSystem::modifiedTime(const std::string& path)
{
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0)
        return 0;
    return static_cast<std::int64_t>(st.st_mtime) * 1000000;
}

std::int64_t VitaFileSystem::fileSize(const std::string& path)
{
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0)
        return -1;
    return static_cast<std::int64_t>(st.st_size);
}

bool VitaFileSystem::makeDirectory(const std::string& path)
{
    std::string dir = path;
    if (!dir.empty() && dir.back() == '/')
        dir.pop_back();
    return ::mkdir(dir.c_str(), 0777) == 0 || exists(dir);
}

bool VitaFileSystem::remove(const std::string& path)
{
    std::string name = path;
    if (!name.empty() && name.back() == '/') {
        name.pop_back();
        return ::rmdir(name.c_str()) == 0;
    }
    return std::remove(name.c_str()) == 0;
}

bool VitaFileSystem::rename(const std::string& from, const std::string& to)
{
    return std::rename(from.c_str(), to.c_str()) == 0;
}

std::vector<std::string> VitaFileSystem::list(const std::string& path)
{
    std::vector<std::string> entries;
    DIR* dir = ::opendir(path.c_str());
    if (!dir)
        return entries;
    const std::string folder = !path.empty() && path.back() != '/' ? path + '/' : path;
    while (const dirent* entry = ::readdir(dir)) {
        std::string name = entry->d_name;
        if (name == "." || name == "..")
            continue;
        struct stat st{};
        if (::stat((folder + name).c_str(), &st) == 0 && S_ISDIR(st.st_mode))
            name.push_back('/');
        entries.push_back(std::move(name));
    }
    ::closedir(dir);
    return entries;
}

} // namespace vita
