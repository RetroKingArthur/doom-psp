// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/freedoom/freedoom.h"

#include "launcher/update/zip_read.h"
#include "sys/i_system.h"

namespace engine::launcher {

namespace {

constexpr std::int64_t kMegabyte = 1024 * 1024;

std::string baseName(const std::string& path)
{
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string megabytes(std::int64_t bytes)
{
    return std::to_string((bytes + kMegabyte - 1) / kMegabyte) + " MB";
}

} // namespace

const FreedoomRelease& FreedoomPinned()
{
    // (Its manuals and pages stay in the ZIP: the games and the texts
    // Freedoom's licence and credits ask to go with them.)
    static const FreedoomRelease kRelease{
        "0.13.0",
        "https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip",
        24143781,
        "3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59",
        {{"freedoom-0.13.0/freedoom1.wad", 28795076},
         {"freedoom-0.13.0/freedoom2.wad", 28787748},
         {"freedoom-0.13.0/COPYING.txt", 1644},
         {"freedoom-0.13.0/CREDITS.txt", 15872}}};
    return kRelease;
}

std::int64_t FreedoomRoomNeeded(const FreedoomRelease& release)
{
    std::int64_t bytes = release.size;
    for (const FreedoomRelease::File& f : release.files)
        bytes += f.size;
    return bytes;
}

FreedoomInstall::FreedoomInstall(const FreedoomRelease& release, const std::string& zipFolder,
                                 const std::string& wadsFolder)
    : FreedoomInstall(release, zipFolder, wadsFolder, [](const std::string& host) {
          return platform::network() ? platform::network()->connect(host, 443, true) : nullptr;
      })
{}

FreedoomInstall::FreedoomInstall(const FreedoomRelease& release, const std::string& zipFolder,
                                 const std::string& wadsFolder, Connect connect)
    : release_(release), wadsFolder_(wadsFolder)
{
    // Room for it all before anything is fetched (-1: not known here).
    const std::int64_t room = platform::fileSystem().freeBytes(zipFolder);
    const std::int64_t needed = FreedoomRoomNeeded(release_);
    if (room >= 0 && room < needed) {
        fail("THE MEMORY STICK NEEDS " + megabytes(needed) + " FREE (" + megabytes(room) + " ARE)");
        return;
    }
    Release zip;
    zip.tag = release_.version;
    zip.zipUrl = release_.url;
    zip.zipSize = release_.size;
    zip.zipSha256 = release_.sha256;
    I_Printf("freedoom: %s from %s\n", release_.version.c_str(), release_.url.c_str());
    download_ = std::make_unique<ReleaseDownload>(zip, zipFolder, baseName(release_.url),
                                                  std::move(connect));
}

FreedoomInstall::~FreedoomInstall()
{
    if (state_ == State::Downloading)
        stop();
}

void FreedoomInstall::stop()
{
    if (download_)
        download_->stop();
    fail("STOPPED");
}

FreedoomInstall::State FreedoomInstall::fail(const std::string& why)
{
    if (state_ == State::Done || state_ == State::Failed)
        return state_;
    error_ = why;
    state_ = State::Failed;
    I_Printf("freedoom: failed: %s\n", why.c_str());
    return state_;
}

FreedoomInstall::State FreedoomInstall::poll(std::uint32_t micros)
{
    if (state_ == State::Installing)
        return install(download_->path());
    if (state_ != State::Downloading)
        return state_;
    switch (download_->poll(micros)) {
    case ReleaseDownload::State::Working:
        return state_;
    case ReleaseDownload::State::Failed:
        return fail(download_->error());
    case ReleaseDownload::State::Done:
        break;
    }
    // (Said for a poll first: taking the games out takes some seconds.)
    state_ = State::Installing;
    return state_;
}

FreedoomInstall::State FreedoomInstall::install(const std::string& zip)
{
    auto& files = platform::fileSystem();
    std::vector<std::string> written; // (gone again if one fails)
    std::string why;
    {
        ZipReader reader(zip);
        if (!reader.ok())
            why = "THE ZIP COULD NOT BE READ: " + reader.error();
        for (const FreedoomRelease::File& want : release_.files) {
            if (!why.empty())
                break;
            const ZipEntry* entry = nullptr;
            for (const ZipEntry& e : reader.entries())
                if (e.path == want.path)
                    entry = &e;
            if (!entry) {
                why = "NOT IN THE ZIP: " + baseName(want.path);
                break;
            }
            // (A .PART till it is all there: never a half WAD the launcher
            // would take for a game.)
            const std::string to = wadsFolder_ + baseName(want.path);
            if (!reader.extract(*entry, to + ".PART")) {
                why = baseName(want.path) + ": " + reader.error();
                break;
            }
            files.remove(to);
            if (!files.rename(to + ".PART", to)) {
                files.remove(to + ".PART");
                why = baseName(want.path) + ": THE MEMORY STICK WOULD NOT KEEP IT";
                break;
            }
            written.push_back(to);
        }
    } // (the ZIP closed before it is deleted)
    files.remove(zip);
    if (!why.empty()) {
        for (const std::string& path : written)
            files.remove(path);
        return fail(why);
    }
    installed_ = written;
    state_ = State::Done;
    I_Printf("freedoom: %s installed in %s (%zu files)\n", release_.version.c_str(),
             wadsFolder_.c_str(), written.size());
    return state_;
}

} // namespace engine::launcher
