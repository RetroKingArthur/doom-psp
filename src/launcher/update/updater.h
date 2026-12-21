// SPDX-License-Identifier: GPL-2.0-or-later
//
// UPDATE's work, apart from its page: a newer version of the game looked
// for (ReleaseCheck: GitHub's releases), now or (SETTINGS: LAUNCHER: AUTO
// CHECK) once a day as the launcher starts, quietly; what was last heard
// kept in UPDATE.TXT (the day looked, GitHub's answer), so a newer one is
// said by the version till it is the one running.
//
#pragma once

#include "launcher/update/download.h"
#include "launcher/update/release.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

class Updater
{
public:
    // What was last heard, read again (as the launcher starts).
    void load();

    // The launcher's own look, as it starts: AUTO CHECK on, not yet today,
    // and a Wi-Fi that connects by itself (WI-FI AUTO, one remembered: no
    // dialog); begun in the background, nothing said.
    void startQuiet();
    // CHECK FOR UPDATE: `bringUpWifi` brings the Wi-Fi up if it is not (the
    // launcher's, with its dialog and its screen; false: none), then GitHub
    // is asked; note() says how it goes.
    void start(const std::function<bool()>& bringUpWifi);
    // A release's ZIP fetched (`bringUpWifi` as for start), into
    // PSP/PSPDOOM/UPDATE/, checked against GitHub's SHA-256, then put in
    // place: the newer one, or `release` (OTHER VERSIONS': an older one
    // too); stopDownload() ends it.
    void startDownload(const std::function<bool()>& bringUpWifi);
    void startDownload(const Release& release, const std::function<bool()>& bringUpWifi);
    void stopDownload();
    // OTHER VERSIONS: every release for the PSP asked for (`bringUpWifi` as
    // for start); listing() while it is asked, releases() after (the
    // newest first; empty: none heard of yet).
    void startList(const std::function<bool()>& bringUpWifi);
    bool listing() const { return step_ == Step::Listing; }
    const std::vector<Release>& releases() const { return releases_; }
    // The one downloaded or put in place (the newer, or one chosen).
    const Release& target() const { return target_; }
    bool downloading() const { return step_ == Step::Downloading; }
    bool downloaded() const { return downloaded_; }
    // Downloaded, then put in place of the one running (launcher/update/
    // install; the one before kept as another game): it runs from the next
    // start. ready(): this run's, or an earlier's (not yet restarted).
    bool installing() const { return step_ == Step::Installing; }
    // ("Installed X over Y" in UPDATE.TXT: waiting while Y still runs.)
    bool ready() const { return !installed_.empty() && installedOver_ == VersionText(current()); }
    const std::string& installed() const { return installed_; }
    // Downloading: how much of how much (bytes).
    std::int64_t got() const { return download_ ? download_->got() : 0; }
    std::int64_t total() const { return target_.zipSize; }

    // The version the updater takes for the one running: this build's, or
    // -updatefrom X.Y.Z's (to try an update with a release already out).
    static Version current();

    // Once a frame: a look under way moved on. `wifiWanted`: a screen open
    // uses the Wi-Fi (not taken down then, though brought up for a quiet
    // look).
    void tick(bool wifiWanted);

    // A look under way that is said (not the quiet one).
    bool busy() const { return step_ != Step::Idle && !quiet_; }
    // A release heard of, newer than the one running.
    bool newer() const;
    bool known() const { return known_; }
    const Release& latest() const { return latest_; }
    int lookedOn() const { return triedOn_; } // (YYYYMMDD; 0: never)
    // How the last look went (empty: nothing to say); good false: it failed.
    const std::string& note() const { return note_; }
    bool good() const { return good_; }
    void clearNote();
    void setNote(const std::string& note, bool good)
    {
        note_ = note;
        good_ = good;
    }
    // Put in place in this run (not one an earlier run left waiting).
    bool downloadedThisRun() const { return installedNow_; }

private:
    enum class Step
    {
        Idle,
        Wifi,    // the quiet look's Wi-Fi coming up
        Asking,  // GitHub asked
        Listing, // OTHER VERSIONS asked for
        Downloading,
        Installing, // (said for a frame, then done at once: some seconds)
    };
    void save(const std::string& answer);
    void finish(bool wifiWanted);

    Step step_ = Step::Idle;
    std::unique_ptr<ReleaseCheck> check_;
    std::unique_ptr<ReleaseDownload> download_;
    std::unique_ptr<ReleaseList> list_;
    std::vector<Release> releases_;
    Release target_;
    bool downloaded_ = false;   // latest_'s ZIP here, checked (this run)
    std::string zip_;           // that ZIP
    std::string installed_;     // the version put in place (UPDATE.TXT's)
    std::string installedOver_; // the one running then
    bool installedNow_ = false;
    bool quiet_ = false;   // the launcher's own look
    bool ourWifi_ = false; // the Wi-Fi brought up for it alone
    bool known_ = false;
    Release latest_;
    int triedOn_ = 0;
    std::string note_;
    bool good_ = true;
};

} // namespace engine::launcher
