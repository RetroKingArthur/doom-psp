// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/update/release.h"

#include "core/m_json.h"
#include "sys/i_system.h"

#include <cctype>
#include <cstdlib>

namespace engine::launcher {

namespace {

// The API's answer: a release is some 5 KB (its notes the most of it).
constexpr std::int64_t kAnswerMost = 256 * 1024;

// "123" at `p`: its value, `p` past it; false: no digit there.
bool number(const char*& p, int& out)
{
    if (!std::isdigit(static_cast<unsigned char>(*p)))
        return false;
    long value = 0;
    while (std::isdigit(static_cast<unsigned char>(*p)) && value < 100000)
        value = value * 10 + (*p++ - '0');
    out = static_cast<int>(value);
    return true;
}

} // namespace

bool ParseVersion(const std::string& text, Version& out)
{
    const char* p = text.c_str();
    if (*p == 'v' || *p == 'V')
        ++p;
    Version v;
    if (!number(p, v.major) || *p++ != '.' || !number(p, v.minor) || *p++ != '.' ||
        !number(p, v.patch) || *p != '\0')
        return false;
    out = v;
    return true;
}

int CompareVersions(const Version& a, const Version& b)
{
    if (a.major != b.major)
        return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor)
        return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch)
        return a.patch < b.patch ? -1 : 1;
    return 0;
}

std::string VersionText(const Version& v)
{
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

Version OwnVersion()
{
    Version v;
    ParseVersion(DOOM_PSP_VERSION, v);
    return v;
}

namespace {

// A release from its JSON (one of the API's): false, with why, if it is
// not one for the PSP.
bool releaseOf(const JsonValue& j, Release& out, std::string& error)
{
    if (!j.isObject()) {
        error = "not a release";
        return false;
    }
    if (j["draft"].boolean || j["prerelease"].boolean) {
        error = "a draft or a test build";
        return false;
    }
    Release r;
    r.tag = j.stringOr("tag_name");
    if (!ParseVersion(r.tag, r.version)) {
        error = "no version (\"" + r.tag + "\")";
        return false;
    }
    r.name = j.stringOr("name");
    r.notes = j.stringOr("body");
    // ("2026-12-18T20:01:12Z")
    const std::string when = j.stringOr("published_at");
    if (when.size() >= 10 && when[4] == '-' && when[7] == '-')
        r.date = std::atoi(when.substr(0, 4).c_str()) * 10000 +
                 std::atoi(when.substr(5, 2).c_str()) * 100 + std::atoi(when.substr(8, 2).c_str());
    // Its ZIP, by the name the release workflow gives it.
    const std::string zip = "DOOM-for-PSP-" + VersionText(r.version) + ".zip";
    for (const JsonValue& asset : j["assets"].array) {
        if (asset.stringOr("name") != zip)
            continue;
        r.zipUrl = asset.stringOr("browser_download_url");
        r.zipSize = static_cast<std::int64_t>(asset.numberOr("size", 0));
        const std::string digest = asset.stringOr("digest");
        if (digest.rfind("sha256:", 0) == 0 && digest.size() == 7 + 64)
            r.zipSha256 = digest.substr(7);
    }
    // (Before 1.6.0, the EBOOT.PBP alone.)
    for (const JsonValue& asset : j["assets"].array) {
        if (!r.zipUrl.empty() || asset.stringOr("name") != "EBOOT.PBP")
            continue;
        r.bareEboot = true;
        r.zipUrl = asset.stringOr("browser_download_url");
        r.zipSize = static_cast<std::int64_t>(asset.numberOr("size", 0));
        const std::string digest = asset.stringOr("digest");
        if (digest.rfind("sha256:", 0) == 0 && digest.size() == 7 + 64)
            r.zipSha256 = digest.substr(7);
    }
    if (r.zipUrl.empty() || r.zipSize <= 0) {
        error = "no " + zip + " in it";
        return false;
    }
    out = r;
    return true;
}

} // namespace

bool ParseRelease(const char* json, std::size_t size, Release& out, std::string& error)
{
    JsonValue j;
    std::string why;
    if (!M_ParseJson(json, size, j, why) || !j.isObject()) {
        error = "not a release (" + why + ")";
        return false;
    }
    return releaseOf(j, out, error);
}

bool ParseReleases(const char* json, std::size_t size, std::vector<Release>& out,
                   std::string& error)
{
    JsonValue j;
    std::string why;
    if (!M_ParseJson(json, size, j, why) || !j.isArray()) {
        error = "not a list of releases (" + why + ")";
        return false;
    }
    out.clear();
    for (const JsonValue& one : j.array) {
        Release r;
        if (releaseOf(one, r, why)) // (not for the PSP: left out)
            out.push_back(std::move(r));
    }
    return true;
}

ReleaseCheck::ReleaseCheck() : ReleaseCheck(platform::network()->connect(kReleaseHost, 443, true))
{}

ReleaseCheck::ReleaseCheck(std::unique_ptr<platform::StreamSocket> socket)
{
    get_ = std::make_unique<HttpGet>(
        std::move(socket), kReleaseHost, kReleaseTarget,
        [this](const char* data, std::size_t size) {
            answer_.append(data, size);
            return true;
        },
        kAnswerMost);
}

ReleaseCheck::State ReleaseCheck::fail(const std::string& why)
{
    error_ = why;
    I_Printf("update: %s\n", why.c_str());
    return state_ = State::Failed;
}

ReleaseCheck::State ReleaseCheck::poll(std::uint32_t micros)
{
    if (state_ != State::Working)
        return state_;
    switch (get_->poll(micros)) {
    case HttpGet::State::Working:
        return state_;
    case HttpGet::State::Failed:
        return fail(get_->error());
    case HttpGet::State::Done:
        break;
    }
    if (get_->status() != 200)
        return fail("the release page said " + std::to_string(get_->status()));
    std::string why;
    if (!ParseRelease(answer_.data(), answer_.size(), release_, why))
        return fail(why);
    I_Printf("update: latest %s (%s), this %s\n", release_.tag.c_str(),
             newerThanOwn() ? "newer" : "not newer", DOOM_PSP_VERSION);
    return state_ = State::Done;
}

ReleaseList::ReleaseList() : ReleaseList(platform::network()->connect(kReleaseHost, 443, true)) {}

ReleaseList::ReleaseList(std::unique_ptr<platform::StreamSocket> socket)
{
    get_ = std::make_unique<HttpGet>(
        std::move(socket), kReleaseHost, kReleasesTarget,
        [this](const char* data, std::size_t size) {
            answer_.append(data, size);
            return true;
        },
        4 * kAnswerMost);
}

ReleaseList::State ReleaseList::fail(const std::string& why)
{
    error_ = why;
    I_Printf("update: %s\n", why.c_str());
    return state_ = State::Failed;
}

ReleaseList::State ReleaseList::poll(std::uint32_t micros)
{
    if (state_ != State::Working)
        return state_;
    switch (get_->poll(micros)) {
    case HttpGet::State::Working:
        return state_;
    case HttpGet::State::Failed:
        return fail(get_->error());
    case HttpGet::State::Done:
        break;
    }
    if (get_->status() != 200)
        return fail("the release list said " + std::to_string(get_->status()));
    std::string why;
    if (!ParseReleases(answer_.data(), answer_.size(), releases_, why))
        return fail(why);
    I_Printf("update: %d releases for the PSP\n", static_cast<int>(releases_.size()));
    return state_ = State::Done;
}

} // namespace engine::launcher
