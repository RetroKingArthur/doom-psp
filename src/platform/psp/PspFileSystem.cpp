// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspFileSystem.h"

#include "PspSystem.h"

#include <pspiofilemgr.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace psp {

namespace {

// A file that survives sleep/resume: after the console resumes, Memory
// Stick handles opened before the sleep are dead, so the file reopens itself
// at the same position on first use.
//
// Files opened for reading read ahead. Each Memory Stick access costs about
// a millisecond, and the engine reads a WAD lump by lump (a seek and a
// small read each, thousands at start-up). Where it reads on from where it
// stopped (sprites, sounds, flats lie together) the block doubles up to
// kMaxBlock, so one access serves a run of lumps; where it jumps about
// (texture patches, in texture order) blocks stay small, as a large one
// would mostly be read for nothing (128 KB blocks throughout made start-up
// take 8 s instead of 3.4).
class SceFile final : public platform::File
{
public:
    SceFile(SceUID fd, std::string path, Mode mode)
        : fd_(fd), path_(std::move(path)), mode_(mode), generation_(PspSystem::resumeGeneration())
    {
        if (mode_ == Mode::Read) {
            size_ = sceIoLseek(fd_, 0, PSP_SEEK_END);
            sceIoLseek(fd_, 0, PSP_SEEK_SET);
        }
    }
    ~SceFile() override { sceIoClose(fd_); }

    SceFile(const SceFile&) = delete;
    SceFile& operator=(const SceFile&) = delete;

    std::size_t read(void* dst, std::size_t bytes) override
    {
        revive();
        if (mode_ != Mode::Read)
            return 0;
        auto* out = static_cast<std::uint8_t*>(dst);
        std::size_t done = 0;
        while (done < bytes && pos_ < size_) {
            const std::size_t want = bytes - done;
            if (pos_ >= bufferStart_ && pos_ < bufferStart_ + bufferLength_) {
                const auto offset = static_cast<std::size_t>(pos_ - bufferStart_);
                const std::size_t n = std::min(want, bufferLength_ - offset);
                std::memcpy(out + done, buffer_.data() + offset, n);
                done += n;
                pos_ += static_cast<SceOff>(n);
                continue;
            }
            if (want >= kMaxBlock) {
                // Large: straight into the destination.
                const int n = readAt(pos_, out + done, want);
                if (n <= 0)
                    break;
                done += static_cast<std::size_t>(n);
                pos_ += n;
                continue;
            }
            // Reading on (from the block's end or a little past it, skipping
            // lumps not wanted) or jumping elsewhere?
            const SceOff end = bufferStart_ + static_cast<SceOff>(bufferLength_);
            const bool sequential =
                bufferLength_ > 0 && pos_ >= end && pos_ - end < static_cast<SceOff>(kMinBlock);
            block_ = sequential ? std::min(block_ * 2, kMaxBlock) : kMinBlock;
            if (!fill(pos_, std::max(block_, want)))
                break;
        }
        return done;
    }

    std::size_t write(const void* src, std::size_t bytes) override
    {
        revive();
        const int n = sceIoWrite(fd_, src, static_cast<SceSize>(bytes));
        if (n <= 0)
            return 0;
        pos_ += n;
        return static_cast<std::size_t>(n);
    }

    bool seek(std::int64_t offset, Origin origin) override
    {
        revive();
        if (mode_ == Mode::Read) {
            // Only where the next read starts; no system call.
            SceOff p = offset;
            if (origin == Origin::Current)
                p += pos_;
            else if (origin == Origin::End)
                p += size_;
            if (p < 0 || p > size_)
                return false;
            pos_ = p;
            return true;
        }
        int whence = PSP_SEEK_SET;
        if (origin == Origin::Current)
            whence = PSP_SEEK_CUR;
        else if (origin == Origin::End)
            whence = PSP_SEEK_END;
        const SceOff p = sceIoLseek(fd_, offset, whence);
        if (p < 0)
            return false;
        pos_ = p;
        return true;
    }

    std::int64_t tell() const override { return pos_; }

    std::int64_t size() const override
    {
        if (mode_ == Mode::Read)
            return size_;
        const_cast<SceFile*>(this)->revive();
        const SceOff end = sceIoLseek(fd_, 0, PSP_SEEK_END);
        sceIoLseek(fd_, pos_, PSP_SEEK_SET);
        return end;
    }

private:
    // Sizes from replaying the start-up's reads against the Memory Stick's
    // measured costs (~0.6 ms an access, ~10 MB/s).
    static constexpr std::size_t kMinBlock = 2 * 1024;
    static constexpr std::size_t kMaxBlock = 64 * 1024;

    // Reads at `at` (the handle's own position is only tracked here).
    int readAt(SceOff at, void* dst, std::size_t bytes)
    {
        if (at != osPos_ && sceIoLseek(fd_, at, PSP_SEEK_SET) != at) {
            osPos_ = -1;
            return -1;
        }
        const int n = sceIoRead(fd_, dst, static_cast<SceSize>(bytes));
        osPos_ = n > 0 ? at + n : -1;
        return n;
    }

    // Loads `bytes` from `at` (rounded down to a sector).
    bool fill(SceOff at, std::size_t bytes)
    {
        if (buffer_.empty())
            buffer_.resize(kMaxBlock + 2048);
        const SceOff start = at & ~SceOff{2047};
        bytes = std::min(bytes + static_cast<std::size_t>(at - start), buffer_.size());
        const int n = readAt(start, buffer_.data(), bytes);
        if (n <= 0 || start + n <= at) {
            bufferLength_ = 0;
            return false;
        }
        bufferStart_ = start;
        bufferLength_ = static_cast<std::size_t>(n);
        return true;
    }

    void revive()
    {
        const unsigned now = PspSystem::resumeGeneration();
        if (now == generation_)
            return;
        generation_ = now;
        sceIoClose(fd_);
        // Never truncate on reopen: the file already holds what we wrote.
        const int flags = mode_ == Mode::Read ? PSP_O_RDONLY : PSP_O_WRONLY;
        fd_ = sceIoOpen(path_.c_str(), flags, 0777);
        osPos_ = -1;
        if (fd_ >= 0 && mode_ != Mode::Read)
            sceIoLseek(fd_, pos_, PSP_SEEK_SET);
    }

    SceUID fd_;
    std::string path_;
    Mode mode_;
    unsigned generation_;
    SceOff pos_ = 0; // where the next read or write goes
    // Reading: the file size, the handle's position (-1: unknown) and the
    // read-ahead block.
    SceOff size_ = 0;
    SceOff osPos_ = 0;
    std::vector<std::uint8_t> buffer_;
    SceOff bufferStart_ = 0;
    std::size_t bufferLength_ = 0;
    std::size_t block_ = kMinBlock; // next block size
};

} // namespace

PspFileSystem::PspFileSystem(const char* executablePath)
{
    std::string path = executablePath ? executablePath : "";
    const auto slash = path.find_last_of('/');
    if (slash != std::string::npos)
        programDir_ = path.substr(0, slash + 1);
    else
        programDir_ = "ms0:/PSP/GAME/DOOM/";
    // The WADs (and mods, in any folders) in WADS/ there: made at the first
    // start, for the player to fill.
    dataDir_ = programDir_ + "WADS/";
    if (programDir_.rfind("ms0:", 0) == 0 || programDir_.rfind("ef0:", 0) == 0)
        makeDirectory(programDir_ + "WADS");

    // The program's own files (settings, lists, players' icons, cache) in a
    // folder of their own, PSP/PSPDOOM/ on the storage it runs from (the
    // PSP Go's internal storage, else the Memory Stick), its logs in
    // DEBUG/ there: the EBOOT's folder keeps the EBOOT and WADS/. (Not in
    // PSP/GAME nor PSP/SAVEDATA: the system would list it as broken data.)
    // PSPLink's host: next to it.
    const bool host = programDir_.rfind("host", 0) == 0;
    const std::string device = programDir_.rfind("ef0:", 0) == 0 ? "ef0:" : "ms0:";
    if (host) {
        saveDir_ = programDir_;
    } else {
        saveDir_ = device + "/PSP/PSPDOOM/";
        makeDirectory(device + "/PSP");
        makeDirectory(device + "/PSP/PSPDOOM");
        // Where earlier versions kept them: next to the EBOOT, or (from
        // read-only media) in PSP/SAVEDATA/DOOMPSP.
        const bool writable =
            programDir_.rfind("ms0:", 0) == 0 || programDir_.rfind("ef0:", 0) == 0;
        moveOldFiles(writable ? programDir_ : "ms0:/PSP/SAVEDATA/DOOMPSP/");
    }
}

bool PspFileSystem::moveFile(const std::string& from, const std::string& to)
{
    // Copied, then the original removed once the copy is whole (a rename
    // cannot cross folders on the Memory Stick).
    auto in = open(from, platform::File::Mode::Read);
    if (!in)
        return false;
    std::vector<char> data(static_cast<std::size_t>(std::max<std::int64_t>(in->size(), 0)));
    if (!in->readExact(data.data(), data.size()))
        return false;
    in.reset();
    {
        auto out = open(to, platform::File::Mode::Write);
        if (!out || out->write(data.data(), data.size()) != data.size())
            return false;
    }
    auto check = open(to, platform::File::Mode::Read);
    if (!check || check->size() != static_cast<std::int64_t>(data.size()))
        return false;
    check.reset();
    return remove(from);
}

void PspFileSystem::moveOldFiles(const std::string& from)
{
    // Once: when the new folder has no settings yet and the old one has.
    if (from == saveDir_ || exists(saveDir_ + "default.cfg") || !exists(from + "default.cfg"))
        return;
    static const char* const kFiles[] = {"default.cfg", "servers.txt",   "quickchat.txt",
                                         "player.id",   "addresses.txt", "launch.txt",
                                         "playing.txt", "scan.cache"};
    for (const char* name : kFiles)
        if (exists(from + name))
            moveFile(from + name, saveDir_ + name);
    // The folders' files: the players' icons, and the player's own PNGs.
    for (const char* folder : {"players/", "icons/"}) {
        const std::vector<std::string> names = list(from + folder);
        if (names.empty())
            continue;
        makeDirectory(saveDir_ + std::string(folder, std::strlen(folder) - 1));
        bool all = true;
        for (const std::string& name : names)
            if (name.back() != '/')
                all = moveFile(from + folder + name, saveDir_ + folder + name) && all;
        if (all)
            sceIoRmdir((from + std::string(folder, std::strlen(folder) - 1)).c_str());
    }
}

std::unique_ptr<platform::File> PspFileSystem::open(const std::string& path,
                                                    platform::File::Mode mode)
{
    const int flags = mode == platform::File::Mode::Read
                          ? PSP_O_RDONLY
                          : (PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC);
    const SceUID fd = sceIoOpen(path.c_str(), flags, 0777);
    if (fd < 0)
        return nullptr;
    return std::make_unique<SceFile>(fd, path, mode);
}

namespace {

// A folder named as the engine names them (".../CACHE/"), as the PSP takes
// it: without the slash at the end (its sceIoMkdir, sceIoGetstat and
// sceIoRmdir fail with it, where an emulator does not), a device's root
// ("ms0:/") kept.
std::string bare(const std::string& path)
{
    std::string name = path;
    while (name.size() > 1 && name.back() == '/' && name[name.size() - 2] != ':')
        name.pop_back();
    return name;
}

} // namespace

bool PspFileSystem::exists(const std::string& path)
{
    SceIoStat st{};
    return sceIoGetstat(bare(path).c_str(), &st) >= 0;
}

std::int64_t PspFileSystem::modifiedTime(const std::string& path)
{
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0)
        return 0;
    const ScePspDateTime& t = st.sce_st_mtime;
    // (Packed in order: year, month, day, hour, minute, second, microsecond.)
    std::int64_t v = t.year;
    v = v * 13 + t.month;
    v = v * 32 + t.day;
    v = v * 24 + t.hour;
    v = v * 60 + t.minute;
    v = v * 60 + t.second;
    return v * 1000000 + t.microsecond;
}

bool PspFileSystem::remove(const std::string& path)
{
    // (A folder, empty: sceIoRemove takes files only; tried first, as an
    // emulator's sceIoRemove may say a folder went when it did not.)
    const std::string name = bare(path);
    return sceIoRmdir(name.c_str()) >= 0 || sceIoRemove(name.c_str()) >= 0;
}

bool PspFileSystem::makeDirectory(const std::string& path)
{
    const std::string name = bare(path);
    return sceIoMkdir(name.c_str(), 0777) >= 0 || exists(name);
}

std::vector<std::string> PspFileSystem::list(const std::string& path)
{
    std::vector<std::string> entries;
    const SceUID dir = sceIoDopen(path.c_str());
    if (dir < 0)
        return entries;
    SceIoDirent entry{};
    while (sceIoDread(dir, &entry) > 0) {
        std::string name = entry.d_name;
        if (name != "." && name != "..") {
            if (FIO_S_ISDIR(entry.d_stat.st_mode))
                name.push_back('/');
            entries.push_back(std::move(name));
        }
        entry = {};
    }
    sceIoDclose(dir);
    return entries;
}

} // namespace psp
