// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/update/updater.h"

#include "core/m_argv.h"
#include "launcher/update/install.h"
#include "game/m_settings.h"
#include "sys/i_net.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace engine::launcher {

namespace {

// What was last heard: "looked YYYYMMDD", then GitHub's answer (the
// release, as JSON) when there was one.
std::string updatesPath()
{
    return platform::fileSystem().saveDirectory() + "UPDATE.TXT";
}

constexpr char kLookedLine[] = "looked ";
constexpr char kInstalledLine[] = "installed ";

// How much of a look, of a download, a frame of the launcher's takes (its
// loop sleeps some 15 ms a frame besides).
constexpr std::uint32_t kCheckMicros = 3000;
constexpr std::uint32_t kDownloadMicros = 10000;

std::string readAll(const std::string& path)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return {};
    std::string text(static_cast<std::size_t>(std::max<std::int64_t>(0, file->size())), '\0');
    text.resize(file->read(text.data(), text.size()));
    return text;
}

std::string upper(std::string text)
{
    for (char& c : text)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

} // namespace

Version Updater::current()
{
    Version v = OwnVersion();
    if (const int p = M_CheckParm("-updatefrom"); p && p < myargc - 1)
        ParseVersion(myargv[p + 1], v);
    return v;
}

bool Updater::newer() const
{
    return known_ && CompareVersions(latest_.version, current()) > 0;
}

void Updater::startDownload(const std::function<bool()>& bringUpWifi)
{
    if (newer())
        startDownload(latest_, bringUpWifi);
}

void Updater::startList(const std::function<bool()>& bringUpWifi)
{
    if (step_ != Step::Idle)
        return;
    platform::NetAddress own;
    if (!platform::network() || (!platform::network()->localAddress(own) && !bringUpWifi())) {
        note_ = "NO WI-FI CONNECTION: IS ITS SWITCH ON?";
        good_ = false;
        return;
    }
    list_ = std::make_unique<ReleaseList>();
    step_ = Step::Listing;
    quiet_ = false;
    ourWifi_ = false;
    note_ = "ASKING GITHUB FOR ITS VERSIONS...";
    good_ = true;
}

void Updater::startDownload(const Release& release, const std::function<bool()>& bringUpWifi)
{
    if (step_ != Step::Idle || release.tag == VersionText(current()))
        return;
    platform::NetAddress own;
    if (!platform::network() || (!platform::network()->localAddress(own) && !bringUpWifi())) {
        note_ = "NO WI-FI CONNECTION: IS ITS SWITCH ON?";
        good_ = false;
        return;
    }
    downloaded_ = false;
    target_ = release;
    download_ = std::make_unique<ReleaseDownload>(target_, platform::fileSystem().saveDirectory() +
                                                               "UPDATE/");
    step_ = Step::Downloading;
    quiet_ = false;
    ourWifi_ = false;
    note_.clear();
    good_ = true;
}

void Updater::stopDownload()
{
    if (step_ != Step::Downloading)
        return;
    download_->stop();
    download_.reset();
    step_ = Step::Idle;
    note_ = "DOWNLOAD STOPPED";
    good_ = true;
}

void Updater::clearNote()
{
    note_.clear();
    good_ = true;
}

void Updater::load()
{
    // Its lines ("looked YYYYMMDD", "installed X.Y.Z"), then the answer.
    const std::string text = readAll(updatesPath());
    std::size_t at = 0;
    while (at < text.size() && text[at] != '{') {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = text.substr(at, end - at);
        if (line.compare(0, sizeof(kLookedLine) - 1, kLookedLine) == 0)
            triedOn_ = std::atoi(line.c_str() + sizeof(kLookedLine) - 1);
        if (line.compare(0, sizeof(kInstalledLine) - 1, kInstalledLine) == 0) {
            // ("installed X.Y.Z over A.B.C")
            const std::string what = line.substr(sizeof(kInstalledLine) - 1);
            const std::size_t over = what.find(" over ");
            installed_ = what.substr(0, over);
            installedOver_ = over == std::string::npos ? "" : what.substr(over + 6);
        }
        at = end + 1;
    }
    // (Not the one it was put in over running now: started, done with.)
    if (!ready()) {
        installed_.clear();
        installedOver_.clear();
    }
    std::string why;
    Release r;
    if (at < text.size() && ParseRelease(text.data() + at, text.size() - at, r, why)) {
        latest_ = r;
        known_ = true;
    }
}

void Updater::save(const std::string& answer)
{
    // (No answer this time: the last good one kept.)
    std::string keep = answer;
    if (keep.empty()) {
        const std::string old = readAll(updatesPath());
        if (const std::size_t json = old.find('{'); json != std::string::npos)
            keep = old.substr(json);
    }
    std::string text = kLookedLine + std::to_string(triedOn_) + "\n";
    if (!installed_.empty())
        text += kInstalledLine + installed_ + " over " + installedOver_ + "\n";
    text += keep;
    auto& files = platform::fileSystem();
    auto file = files.open(updatesPath(), platform::File::Mode::Write);
    if (!file || file->write(text.data(), text.size()) != text.size()) {
        file.reset();
        files.remove(updatesPath());
    }
}

void Updater::startQuiet()
{
    const Settings& set = M_Settings();
    const int today = platform::system().today();
    if (!set.launcher_update_check || today == 0 || triedOn_ == today || step_ != Step::Idle ||
        set.wifi_ask || !*set.wifi_name || !platform::network())
        return;
    I_WifiPrepare();
    if (I_WifiStatus().empty())
        return; // (it could not begin: the switch off, the connection gone)
    // (Looked today, whatever comes of it: not again at each return to the
    // launcher.)
    triedOn_ = today;
    save("");
    step_ = Step::Wifi;
    quiet_ = true;
    ourWifi_ = true;
    I_Printf("update: looking for a newer version (AUTO CHECK)\n");
}

void Updater::start(const std::function<bool()>& bringUpWifi)
{
    quiet_ = false;
    if (step_ == Step::Asking)
        return; // (under way: now said)
    if (step_ == Step::Wifi) {
        // (The quiet look's Wi-Fi, still coming up: brought up as asked.)
        I_WifiCancel();
        step_ = Step::Idle;
    }
    ourWifi_ = false;
    platform::NetAddress own;
    if (!platform::network() || (!platform::network()->localAddress(own) && !bringUpWifi())) {
        note_ = "NO WI-FI CONNECTION: IS ITS SWITCH ON?";
        good_ = false;
        return;
    }
    check_ = std::make_unique<ReleaseCheck>();
    step_ = Step::Asking;
    note_ = "LOOKING FOR A NEWER VERSION...";
    good_ = true;
}

void Updater::finish(bool wifiWanted)
{
    step_ = Step::Idle;
    check_.reset();
    if (ourWifi_ && !wifiWanted)
        I_WifiCancel();
    ourWifi_ = false;
}

void Updater::tick(bool wifiWanted)
{
    if (step_ == Step::Installing) {
        std::string why;
        const std::string folder = platform::fileSystem().programDirectory();
        const std::string running = VersionText(OwnVersion());
        if (target_.bareEboot ? InstallProgram(zip_, folder, running, why)
                              : InstallRelease(zip_, folder, running, why)) {
            installed_ = target_.tag;
            installedOver_ = VersionText(current());
            installedNow_ = true;
            save("");
            note_.clear();
            good_ = true;
        } else {
            note_ = "COULD NOT PUT IT IN PLACE: " + why;
            good_ = false;
            platform::fileSystem().remove(zip_);
        }
        downloaded_ = false;
        step_ = Step::Idle;
        return;
    }
    if (step_ == Step::Wifi) {
        switch (platform::network()->connecting()) {
        case platform::Network::Connecting::Up:
            check_ = std::make_unique<ReleaseCheck>();
            step_ = Step::Asking;
            break;
        case platform::Network::Connecting::Yes:
            break;
        default: // (it did not connect: nothing said, looked for again tomorrow)
            I_Printf("update: the Wi-Fi did not connect\n");
            finish(wifiWanted);
        }
        return;
    }
    if (step_ == Step::Downloading) {
        switch (download_->poll(kDownloadMicros)) {
        case ReleaseDownload::State::Working:
            return;
        case ReleaseDownload::State::Done:
            // (Put in place next frame: this one says so first.)
            downloaded_ = true;
            zip_ = download_->path();
            download_.reset();
            step_ = Step::Installing;
            note_ = "PUTTING " + target_.tag + " IN PLACE...";
            good_ = true;
            return;
        case ReleaseDownload::State::Failed:
            note_ = "DOWNLOAD FAILED: " + upper(download_->error());
            good_ = false;
            break;
        }
        download_.reset();
        step_ = Step::Idle;
        return;
    }
    if (step_ == Step::Listing) {
        switch (list_->poll(kCheckMicros)) {
        case ReleaseCheck::State::Working:
            return;
        case ReleaseCheck::State::Done:
            releases_ = list_->releases();
            note_ = releases_.empty() ? "NO VERSIONS FOR THE PSP THERE" : "";
            good_ = !releases_.empty();
            break;
        case ReleaseCheck::State::Failed:
            note_ = "COULD NOT ASK GITHUB: " + upper(list_->error());
            good_ = false;
            break;
        }
        list_.reset();
        step_ = Step::Idle;
        return;
    }
    if (step_ != Step::Asking)
        return;
    switch (check_->poll(kCheckMicros)) {
    case ReleaseCheck::State::Working:
        return;
    case ReleaseCheck::State::Done:
        latest_ = check_->release();
        known_ = true;
        if (const int today = platform::system().today(); today)
            triedOn_ = today;
        save(check_->answer());
        note_ = newer() ? latest_.tag + " IS OUT" : "THIS IS THE NEWEST";
        good_ = true;
        break;
    case ReleaseCheck::State::Failed:
        note_ = "COULD NOT ASK GITHUB: " + upper(check_->error());
        good_ = false;
        break;
    }
    if (quiet_)
        clearNote(); // (the version line says it, if anything)
    finish(wifiWanted);
}

} // namespace engine::launcher
