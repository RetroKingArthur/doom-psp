// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/update/download.h"

#include "sys/i_system.h"

namespace engine::launcher {

namespace {

// Redirects followed at most (GitHub's: one).
constexpr int kMovesMost = 4;
// What a release may be at most (a ZIP of 3 MB now; room to grow).
constexpr std::int64_t kZipMost = 64 * 1024 * 1024;

} // namespace

ReleaseDownload::ReleaseDownload(const Release& release, const std::string& folder)
    : ReleaseDownload(release, folder, [](const std::string& host) {
          return platform::network() ? platform::network()->connect(host, 443, true) : nullptr;
      })
{}

ReleaseDownload::ReleaseDownload(const Release& release, const std::string& folder, Connect connect)
    : ReleaseDownload(release, folder, "DOOM-for-PSP-" + release.tag + ".zip", std::move(connect))
{}

ReleaseDownload::ReleaseDownload(const Release& release, const std::string& folder,
                                 const std::string& name, Connect connect)
    : release_(release), connect_(std::move(connect))
{
    auto& files = platform::fileSystem();
    files.makeDirectory(folder);
    path_ = folder + name;
    part_ = path_ + ".PART";
    files.remove(part_);
    files.remove(path_);
    file_ = files.open(part_, platform::File::Mode::Write);
    if (!file_) {
        fail("THE MEMORY STICK TOOK NOTHING");
        return;
    }
    I_Printf("update: downloading %s (%lld bytes)\n", release_.zipUrl.c_str(),
             static_cast<long long>(release_.zipSize));
    if (!ask(release_.zipUrl))
        fail("NOT AN ADDRESS: " + release_.zipUrl);
}

ReleaseDownload::~ReleaseDownload()
{
    if (state_ == State::Working)
        stop();
}

bool ReleaseDownload::ask(const std::string& url)
{
    // (HTTPS only: what is checked is who sends it as much as what.)
    constexpr char kScheme[] = "https://";
    if (url.compare(0, sizeof(kScheme) - 1, kScheme) != 0)
        return false;
    const std::size_t hostAt = sizeof(kScheme) - 1;
    const std::size_t slash = url.find('/', hostAt);
    const std::string host =
        url.substr(hostAt, slash == std::string::npos ? std::string::npos : slash - hostAt);
    const std::string target = slash == std::string::npos ? "/" : url.substr(slash);
    if (host.empty() || host.find_first_of(":@ ") != std::string::npos)
        return false;
    get_ = std::make_unique<HttpGet>(
        connect_(host), host, target,
        [this](const char* data, std::size_t size) {
            sha_.update(data, size);
            got_ += static_cast<std::int64_t>(size);
            return file_ && file_->write(data, size) == size;
        },
        kZipMost);
    return true;
}

ReleaseDownload::State ReleaseDownload::fail(const std::string& why)
{
    if (state_ != State::Working)
        return state_;
    error_ = why;
    state_ = State::Failed;
    get_.reset();
    file_.reset();
    platform::fileSystem().remove(part_);
    I_Printf("update: download failed: %s\n", why.c_str());
    return state_;
}

void ReleaseDownload::stop()
{
    fail("STOPPED");
}

ReleaseDownload::State ReleaseDownload::finish()
{
    get_.reset();
    file_.reset();
    if (got_ != release_.zipSize)
        return fail("NOT ALL OF IT CAME (" + std::to_string(got_) + " OF " +
                    std::to_string(release_.zipSize) + " BYTES)");
    const std::string sha = Sha256::hex(sha_.finish());
    if (!release_.zipSha256.empty() && sha != release_.zipSha256)
        return fail("IT IS NOT THE ONE GITHUB GAVE (ITS SHA-256 DIFFERS)");
    auto& files = platform::fileSystem();
    if (!files.rename(part_, path_))
        return fail("THE MEMORY STICK WOULD NOT KEEP IT");
    I_Printf("update: %s downloaded, SHA-256 %s\n", path_.c_str(),
             release_.zipSha256.empty() ? "(none given)" : "as given");
    state_ = State::Done;
    return state_;
}

ReleaseDownload::State ReleaseDownload::poll(std::uint32_t micros)
{
    if (state_ != State::Working)
        return state_;
    switch (get_->poll(micros)) {
    case HttpGet::State::Working:
        return state_;
    case HttpGet::State::Done:
        return finish();
    case HttpGet::State::Failed:
        break;
    }
    // A redirect: asked again where it says (nothing of it written: a
    // redirect's body is not the file's).
    if (const std::string to = get_->movedTo(); !to.empty() && got_ == 0) {
        if (++moves_ > kMovesMost)
            return fail("SENT ON TOO MANY TIMES");
        I_Printf("update: sent on to %s\n", to.substr(0, to.find('?')).c_str());
        if (!ask(to))
            return fail("SENT ON TO NOT AN HTTPS ADDRESS");
        return state_;
    }
    return fail(get_->error());
}

} // namespace engine::launcher
