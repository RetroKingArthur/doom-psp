// SPDX-License-Identifier: GPL-2.0-or-later
//
// The reads (and writes) the engine asks for, over the PSP's file API
// (SceIo: the official calls, wrapped): what is read ahead and how far, a
// file reopened after sleep, a long read in the background with the screen
// kept moving. No sceIo call of its own.
//
#include "PspFileSystem.h"

#include "PspSystem.h"
#include "SceIo.h"

#include <pspthreadman.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace psp {

namespace {

// setReadWait's: called while a long read waits, on its thread only.
void (*g_readWait)() = nullptr;
SceUID g_readWaitThread = -1;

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
//
// A small one is read whole and let go of at once: the system has few
// handles to give (with nine WADs open and the log, no cache file could be
// opened: Legacy of Rust with Crispy n Brutal, whose weapons are five small
// WADs, kept nothing and made it all again at each level).
class PspFile final : public platform::File
{
public:
    PspFile(sceio::Handle fd, std::string path, Mode mode)
        : fd_(fd), path_(std::move(path)), mode_(mode), generation_(PspSystem::resumeGeneration())
    {
        if (mode_ == Mode::Read) {
            size_ = sceio::seek(fd_, 0, sceio::From::End);
            sceio::seek(fd_, 0);
            if (size_ > 0 && size_ <= static_cast<std::int64_t>(kWholeFile))
                readWhole();
        }
    }
    ~PspFile() override
    {
        if (!whole_)
            sceio::close(fd_);
    }

    PspFile(const PspFile&) = delete;
    PspFile& operator=(const PspFile&) = delete;

    std::size_t read(void* dst, std::size_t bytes) override
    {
        revive();
        if (mode_ != Mode::Read)
            return 0;
        auto* out = static_cast<std::uint8_t*>(dst);
        std::size_t done = 0;
        while (done < bytes && pos_ < size_) {
            const std::size_t want = bytes - done;
            if (pos_ >= bufferStart_ &&
                pos_ < bufferStart_ + static_cast<std::int64_t>(bufferLength_)) {
                const auto offset = static_cast<std::size_t>(pos_ - bufferStart_);
                const std::size_t n = std::min(want, bufferLength_ - offset);
                std::memcpy(out + done, buffer_.data() + offset, n);
                done += n;
                pos_ += static_cast<std::int64_t>(n);
                continue;
            }
            if (want >= kMaxBlock) {
                // Large: straight into the destination (in the background,
                // the loading screen moving meanwhile).
                const int n = readAt(pos_, out + done, want, true);
                if (n <= 0)
                    break;
                done += static_cast<std::size_t>(n);
                pos_ += n;
                continue;
            }
            // Reading on (from the block's end or a little past it, skipping
            // lumps not wanted) or jumping elsewhere?
            const std::int64_t end = bufferStart_ + static_cast<std::int64_t>(bufferLength_);
            const bool sequential = bufferLength_ > 0 && pos_ >= end &&
                                    pos_ - end < static_cast<std::int64_t>(kMinBlock);
            block_ = sequential ? std::min(block_ * 2, kMaxBlock) : kMinBlock;
            if (!fill(pos_, std::max(block_, want)))
                break;
        }
        return done;
    }

    std::size_t write(const void* src, std::size_t bytes) override
    {
        revive();
        const int n = sceio::write(fd_, src, bytes);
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
            std::int64_t p = offset;
            if (origin == Origin::Current)
                p += pos_;
            else if (origin == Origin::End)
                p += size_;
            if (p < 0 || p > size_)
                return false;
            pos_ = p;
            return true;
        }
        sceio::From from = sceio::From::Start;
        if (origin == Origin::Current)
            from = sceio::From::Current;
        else if (origin == Origin::End)
            from = sceio::From::End;
        const std::int64_t p = sceio::seek(fd_, offset, from);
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
        const_cast<PspFile*>(this)->revive();
        const std::int64_t end = sceio::seek(fd_, 0, sceio::From::End);
        sceio::seek(fd_, pos_);
        return end;
    }

private:
    // Sizes from replaying the start-up's reads against the Memory Stick's
    // measured costs (~0.6 ms an access, ~10 MB/s).
    static constexpr std::size_t kMinBlock = 2 * 1024;
    static constexpr std::size_t kMaxBlock = 64 * 1024;
    // (No more than a larger file's read-ahead block takes.)
    static constexpr std::size_t kWholeFile = 64 * 1024;

    // The file in the read-ahead block, all of it, and its handle closed.
    // (Not read: left open, as a large one.)
    void readWhole()
    {
        const auto bytes = static_cast<std::size_t>(size_);
        buffer_.resize(bytes);
        if (readAt(0, buffer_.data(), bytes) != static_cast<int>(bytes)) {
            std::vector<std::uint8_t>().swap(buffer_);
            osPos_ = -1;
            return;
        }
        bufferLength_ = bytes;
        sceio::close(fd_);
        whole_ = true;
    }

    // Reads at `at` (the handle's own position is only tracked here).
    // `waiting`: a long read, on setReadWait's thread, done in the background
    // with its wait called until it is through.
    int readAt(std::int64_t at, void* dst, std::size_t bytes, bool waiting = false)
    {
        if (at != osPos_ && sceio::seek(fd_, at) != at) {
            osPos_ = -1;
            return -1;
        }
        int n = -1;
        if (waiting && g_readWait && sceKernelGetThreadId() == g_readWaitThread &&
            sceio::readAsync(fd_, dst, bytes)) {
            std::int64_t got = -1;
            sceio::Poll state = sceio::Poll::Busy;
            while ((state = sceio::pollAsync(fd_, got)) == sceio::Poll::Busy) {
                g_readWait();
                sceKernelDelayThread(2000); // (the Memory Stick's thread runs)
            }
            n = state == sceio::Poll::Done ? static_cast<int>(got) : -1;
        } else {
            n = sceio::read(fd_, dst, bytes);
        }
        osPos_ = n > 0 ? at + n : -1;
        return n;
    }

    // Loads `bytes` from `at` (rounded down to a sector).
    bool fill(std::int64_t at, std::size_t bytes)
    {
        if (buffer_.empty())
            buffer_.resize(kMaxBlock + 2048);
        const std::int64_t start = at & ~std::int64_t{2047};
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
        if (whole_)
            return;
        const unsigned now = PspSystem::resumeGeneration();
        if (now == generation_)
            return;
        generation_ = now;
        sceio::close(fd_);
        // Never truncate on reopen: the file already holds what we wrote.
        fd_ = sceio::open(path_, mode_ == Mode::Read ? sceio::Open::Read : sceio::Open::Write);
        osPos_ = -1;
        if (fd_ >= 0 && mode_ != Mode::Read)
            sceio::seek(fd_, pos_);
    }

    sceio::Handle fd_;
    std::string path_;
    Mode mode_;
    unsigned generation_;
    std::int64_t pos_ = 0; // where the next read or write goes
    // Reading: the file size, the handle's position (-1: unknown) and the
    // read-ahead block.
    std::int64_t size_ = 0;
    std::int64_t osPos_ = 0;
    std::vector<std::uint8_t> buffer_;
    std::int64_t bufferStart_ = 0;
    std::size_t bufferLength_ = 0;
    std::size_t block_ = kMinBlock; // next block size
    bool whole_ = false;            // all of it in the block, the handle closed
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
    // The WADs (and mods, in any folders) in WADS/ there, for the player to
    // fill. (The installation makes each folder: this only names them.)
    dataDir_ = programDir_ + "WADS/";
    // The version an update kept (UPDATE: PSP/GAME/DOOM_PREV/, started from
    // the PSP's menu to go back): the main folder's WADs, the player's.
    constexpr char kKept[] = "_PREV/";
    const std::size_t kept = programDir_.size() >= sizeof(kKept) - 1
                                 ? programDir_.size() - (sizeof(kKept) - 1)
                                 : std::string::npos;
    if (kept != std::string::npos && programDir_.compare(kept, std::string::npos, kKept) == 0) {
        const std::string mainWads = programDir_.substr(0, kept) + "/WADS/";
        if (exists(mainWads))
            dataDir_ = mainWads;
    }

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
        // Where earlier versions kept them: next to the EBOOT, or (from
        // read-only media) in PSP/SAVEDATA/DOOMPSP.
        const bool writable =
            programDir_.rfind("ms0:", 0) == 0 || programDir_.rfind("ef0:", 0) == 0;
        formerSaveDir_ = writable ? programDir_ : "ms0:/PSP/SAVEDATA/DOOMPSP/";
    }
}

std::vector<std::string> PspFileSystem::formerSaveDirectories() const
{
    if (formerSaveDir_.empty())
        return {};
    return {formerSaveDir_};
}

std::unique_ptr<platform::File> PspFileSystem::open(const std::string& path,
                                                    platform::File::Mode mode)
{
    const sceio::Handle fd = sceio::open(
        path, mode == platform::File::Mode::Read ? sceio::Open::Read : sceio::Open::Create);
    if (fd < 0)
        return nullptr;
    return std::make_unique<PspFile>(fd, path, mode);
}

namespace {

// A folder named as the engine names them (".../CACHE/"), as the PSP takes
// it: without the slash at the end (making, asking after and removing a
// folder fail with it, where an emulator does not), a device's root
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
    sceio::Stat st;
    return sceio::stat(bare(path), st);
}

std::int64_t PspFileSystem::modifiedTime(const std::string& path)
{
    sceio::Stat st;
    return sceio::stat(path, st) ? st.modified : 0;
}

std::int64_t PspFileSystem::fileSize(const std::string& path)
{
    sceio::Stat st;
    return sceio::stat(path, st) ? st.size : -1;
}

bool PspFileSystem::remove(const std::string& path)
{
    // (A folder, empty: removeFile takes files only; tried first, as an
    // emulator's may say a folder went when it did not.)
    const std::string name = bare(path);
    return sceio::removeDirectory(name) || sceio::removeFile(name);
}

bool PspFileSystem::rename(const std::string& from, const std::string& to)
{
    return sceio::rename(from, to);
}

std::int64_t PspFileSystem::freeBytes(const std::string& path)
{
    return sceio::freeBytes(path);
}

bool PspFileSystem::makeDirectory(const std::string& path)
{
    const std::string name = bare(path);
    return sceio::makeDirectory(name) || exists(name);
}

std::vector<std::string> PspFileSystem::list(const std::string& path)
{
    std::vector<std::string> names;
    for (const Entry& e : listWithSizes(path))
        names.push_back(e.name);
    return names;
}

std::vector<platform::FileSystem::Entry> PspFileSystem::listWithSizes(const std::string& path)
{
    // (The listing carries each file's size and time: no stat a file, each
    // a walk down its folders again.)
    std::vector<sceio::Entry> found;
    sceio::list(path, found);
    std::vector<Entry> entries;
    entries.reserve(found.size());
    for (sceio::Entry& f : found) {
        Entry e;
        e.name = std::move(f.name);
        if (f.stat.directory) {
            e.name.push_back('/');
        } else {
            e.size = f.stat.size;
            e.modified = f.stat.modified;
        }
        entries.push_back(std::move(e));
    }
    return entries;
}

void PspFileSystem::setReadWait(void (*wait)())
{
    g_readWait = wait;
    g_readWaitThread = sceKernelGetThreadId();
}

} // namespace psp
