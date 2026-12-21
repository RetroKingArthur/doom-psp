// SPDX-License-Identifier: GPL-2.0-or-later
//
// GET FREEDOOM: the free game offered when there is nothing to play (no
// WADs yet). Freedoom's release, pinned here (its address, its size, its
// SHA-256: the one this build was made for, nothing asked of anyone), its
// ZIP fetched over HTTPS and checked, its two games and the texts its
// licence asks to go with them put in WADS/.
//
#pragma once

#include "launcher/update/download.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

struct FreedoomRelease
{
    std::string version; // "0.13.0"
    std::string url;     // its ZIP (https)
    std::int64_t size = 0;
    std::string sha256; // 64 hex digits
    // What is taken out of the ZIP, by its path there, and how big it is
    // (for the room needed before anything is fetched).
    struct File
    {
        std::string path;
        std::int64_t size = 0;
    };
    std::vector<File> files;
};

// Freedoom 0.13.0, as freedoom/freedoom's GitHub release has it.
const FreedoomRelease& FreedoomPinned();

// The Memory Stick's room it needs: the ZIP and what comes out of it.
std::int64_t FreedoomRoomNeeded(const FreedoomRelease& release);

class FreedoomInstall
{
public:
    enum class State
    {
        Downloading,
        Installing, // (one poll: the files taken out of the ZIP)
        Done,       // installed(): the files put in place
        Failed,     // error(): why (nothing of it left behind)
    };
    using Connect = ReleaseDownload::Connect;

    // `release`'s ZIP fetched into `zipFolder` (deleted once used), its
    // files into `wadsFolder`.
    FreedoomInstall(const FreedoomRelease& release, const std::string& zipFolder,
                    const std::string& wadsFolder);
    FreedoomInstall(const FreedoomRelease& release, const std::string& zipFolder,
                    const std::string& wadsFolder, Connect connect);
    ~FreedoomInstall();
    FreedoomInstall(const FreedoomInstall&) = delete;
    FreedoomInstall& operator=(const FreedoomInstall&) = delete;

    State poll(std::uint32_t micros);
    // Stopped by the player: what came so far deleted.
    void stop();

    // Downloading: how much of how much (bytes).
    std::int64_t got() const { return download_ ? download_->got() : 0; }
    std::int64_t total() const { return release_.size; }
    const std::vector<std::string>& installed() const { return installed_; }
    const std::string& error() const { return error_; }

private:
    State fail(const std::string& why);
    State install(const std::string& zip);

    FreedoomRelease release_;
    std::string wadsFolder_;
    std::unique_ptr<ReleaseDownload> download_;
    std::vector<std::string> installed_;
    State state_ = State::Downloading;
    std::string error_;
};

} // namespace engine::launcher
