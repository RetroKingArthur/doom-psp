// SPDX-License-Identifier: GPL-2.0-or-later
//
// UPDATE: the newest release of the game, as its GitHub page has it (the
// releases' API, over HTTPS), against the version running.
//
#pragma once

#include "launcher/games/getmods/http.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

// A release's version: its tag, X.Y.Z (a "v" before it allowed).
struct Version
{
    int major = 0, minor = 0, patch = 0;
};

// False: not X.Y.Z.
bool ParseVersion(const std::string& text, Version& out);
// Below 0: a is the older; 0: the same; above: a is the newer.
int CompareVersions(const Version& a, const Version& b);
std::string VersionText(const Version& v);
// The one running (the VERSION file's, built in).
Version OwnVersion();

// What the latest release has for the PSP.
struct Release
{
    Version version;
    std::string tag;   // "1.9.0"
    std::string name;  // "DOOM for PSP 1.9.0"
    std::string notes; // its pull requests, a line each
    int date = 0;      // when it came out (YYYYMMDD; 0: not said)
    // Its ZIP (DOOM-for-PSP-<tag>.zip): where, how big, its SHA-256 (64
    // hex digits; empty: GitHub said none).
    std::string zipUrl;
    std::int64_t zipSize = 0;
    std::string zipSha256;
};

// The releases' API answer (a release, JSON) read; false, with why: not
// one, a draft or a test build (prerelease), no such version or ZIP.
bool ParseRelease(const char* json, std::size_t size, Release& out, std::string& error);
// The first version with the updater: OTHER VERSIONS offers none older (one
// gone back to could never update itself again).
inline constexpr Version kFirstWithUpdater{1, 9, 0};

// The releases' list (JSON: an array of them, the newest first): those
// that are for the PSP (as ParseRelease takes them) and have the updater
// (kFirstWithUpdater on), in its order; false: not a list.
bool ParseReleases(const char* json, std::size_t size, std::vector<Release>& out,
                   std::string& error);

// Where it is asked.
inline constexpr char kReleaseHost[] = "api.github.com";
inline constexpr char kReleaseTarget[] = "/repos/RetroKingArthur/doom-psp/releases/latest";
inline constexpr char kReleasesTarget[] = "/repos/RetroKingArthur/doom-psp/releases?per_page=40";

// Asks for the latest release, a little at a time (poll, from the
// launcher's loop or a worker).
class ReleaseCheck
{
public:
    enum class State
    {
        Working,
        Done,   // release(): the latest
        Failed, // error(): why
    };

    // Over HTTPS to kReleaseHost; or over `socket` (a test's).
    ReleaseCheck();
    explicit ReleaseCheck(std::unique_ptr<platform::StreamSocket> socket);
    State poll(std::uint32_t micros);

    const Release& release() const { return release_; }
    // What GitHub answered (Done: the release, as JSON; kept to be read
    // again later).
    const std::string& answer() const { return answer_; }
    const std::string& error() const { return error_; }
    // Newer than the one running (Done only).
    bool newer() const { return state_ == State::Done && newerThanOwn(); }

private:
    State fail(const std::string& why);
    bool newerThanOwn() const { return CompareVersions(release_.version, OwnVersion()) > 0; }

    std::unique_ptr<HttpGet> get_;
    std::string answer_;
    State state_ = State::Working;
    Release release_;
    std::string error_;
};

// UPDATE: OTHER VERSIONS: every release there is for the PSP, asked for as
// ReleaseCheck asks for the latest.
class ReleaseList
{
public:
    using State = ReleaseCheck::State;

    ReleaseList();
    explicit ReleaseList(std::unique_ptr<platform::StreamSocket> socket);
    State poll(std::uint32_t micros);

    const std::vector<Release>& releases() const { return releases_; }
    const std::string& error() const { return error_; }

private:
    State fail(const std::string& why);

    std::unique_ptr<HttpGet> get_;
    std::string answer_;
    State state_ = State::Working;
    std::vector<Release> releases_;
    std::string error_;
};

} // namespace engine::launcher
