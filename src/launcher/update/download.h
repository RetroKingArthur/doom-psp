// SPDX-License-Identifier: GPL-2.0-or-later
//
// UPDATE: a release's ZIP fetched (HTTPS, its redirects followed: GitHub's
// download link sends on to where the file is kept) into a folder of the
// game's, a little at a time; kept only when it is all there and its
// SHA-256 is the one GitHub gave (a .PART until then, gone if it is not).
//
#pragma once

#include "launcher/update/release.h"
#include "net/sha256.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace engine::launcher {

class ReleaseDownload
{
public:
    enum class State
    {
        Working,
        Done,   // path(): the ZIP, checked
        Failed, // error(): why (nothing left behind)
    };
    // A connection to `host` (HTTPS's port; a test's its own).
    using Connect = std::function<std::unique_ptr<platform::StreamSocket>(const std::string& host)>;

    // `release`'s ZIP into `folder` (made if it is not there), named
    // DOOM-for-PSP-<tag>.zip, or `name`.
    ReleaseDownload(const Release& release, const std::string& folder);
    ReleaseDownload(const Release& release, const std::string& folder, Connect connect);
    ReleaseDownload(const Release& release, const std::string& folder, const std::string& name,
                    Connect connect);
    ~ReleaseDownload();
    ReleaseDownload(const ReleaseDownload&) = delete;
    ReleaseDownload& operator=(const ReleaseDownload&) = delete;

    State poll(std::uint32_t micros);
    // Stopped by the player: what came so far deleted.
    void stop();

    std::int64_t got() const { return got_; }
    std::int64_t total() const { return release_.zipSize; }
    const std::string& path() const { return path_; }
    const std::string& error() const { return error_; }

private:
    // "https://host/target": asked for (false: not such an address).
    bool ask(const std::string& url);
    State fail(const std::string& why);
    State finish();

    Release release_;
    Connect connect_;
    std::string path_, part_;
    std::unique_ptr<platform::File> file_;
    std::unique_ptr<HttpGet> get_;
    Sha256 sha_;
    std::int64_t got_ = 0;
    int moves_ = 0; // redirects followed
    State state_ = State::Working;
    std::string error_;
};

} // namespace engine::launcher
