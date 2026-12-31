// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: UPDATE's page (the work: launcher/update/updater): this
// version, the newest heard of and what is new in it; CHECK FOR UPDATE,
// DOWNLOAD it, and OTHER VERSIONS (any release for the PSP, an older one
// too). Once one is in place: RESTART NOW TO PLAY IT?
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

namespace {

// "20261221" as "21 DEC 2026".
std::string dateText(int date)
{
    static const char* const kMonths[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                          "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    const int month = date / 100 % 100;
    if (date <= 0 || month < 1 || month > 12)
        return "";
    return std::to_string(date % 100) + " " + kMonths[month - 1] + " " +
           std::to_string(date / 10000);
}

// The page's rows, as they are now.
enum class UpdateRow
{
    Check,    // CHECK FOR UPDATE
    Download, // DOWNLOAD X.Y.Z (a newer one), or RESTART FOR X.Y.Z (one in place)
    Others,   // OTHER VERSIONS
};

std::vector<UpdateRow> updateRows(const Updater& u)
{
    std::vector<UpdateRow> rows{UpdateRow::Check};
    if (u.newer() || u.ready() || u.installing())
        rows.push_back(UpdateRow::Download);
    rows.push_back(UpdateRow::Others);
    return rows;
}

} // namespace

auto Launcher::wifiWanted() const -> bool
{
    return screen_ == Screen::GetMods || screen_ == Screen::Multiplayer ||
           screen_ == Screen::Found || screen_ == Screen::Servers || screen_ == Screen::Wifi;
}

// Put in place this run, not yet answered: the page asks.
auto Launcher::restartAsked() const -> bool
{
    return updater_.ready() && updater_.downloadedThisRun() && !restartAnswered_;
}

// The new one started in this one's place (the one time the program
// starts another: the player said so).
auto Launcher::restartForUpdate() -> void
{
    sound("DSPISTOL");
    M_SaveDefaults();
    draw();
    platform::video().present(screens[0]);
    platform::system().startProgram(platform::fileSystem().programDirectory() + "EBOOT.PBP");
    // (Returned: it could not.)
    updater_.setNote("COULD NOT RESTART: QUIT AND START DOOM AGAIN", false);
}

auto Launcher::drawUpdate(const Look& look) -> void
{
    const Updater& u = updater_;
    const std::string heading = versionsOpen_ ? "OTHER VERSIONS" : "UPDATE";
    drawText(look, (V_UiWidth() - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const int right = V_UiWidth() - 12;
    // The questions: RESTART NOW? (one put in place), INSTALL X.Y.Z? (one
    // chosen among OTHER VERSIONS).
    const auto ask = [&](const std::string& first, const std::string& second,
                         const std::string& note, const char* yes, const char* no) {
        const int y = kListTop + 3 * kRowHeight;
        drawText(look, (V_UiWidth() - textWidth(look, first)) / 2, y, first, look.gold);
        drawText(look, (V_UiWidth() - textWidth(look, second)) / 2, y + 2 * kRowHeight, second,
                 look.white);
        drawFooter(look, {note, Tone::Grey, {{V_ConfirmButton(), yes}, {V_BackButton(), no}}});
    };
    if (restartAsked()) {
        ask(u.installed() + " IS READY", "RESTART NOW TO PLAY IT?",
            "LATER: IT STARTS NEXT TIME (" + std::string(DOOM_PSP_VERSION) +
                " KEPT AS DOOM, PREVIOUS)",
            "RESTART NOW", "LATER");
        return;
    }
    std::string note = !u.note().empty() ? u.note() : "FROM THE GAME'S RELEASES ON GITHUB";
    if (u.downloading())
        note = "DOWNLOADING " + u.target().tag + ": " + megabytes(u.got()) + " OF " +
               megabytes(u.total());
    const Tone tone = !u.good() ? Tone::Warn : u.busy() || u.newer() ? Tone::Gold : Tone::Grey;
    const char* back = u.downloading() ? "STOP" : "BACK";

    if (versionsOpen_) {
        const std::vector<Release>& all = u.releases();
        if (versionAsked_ >= 0 && versionAsked_ < static_cast<int>(all.size()) &&
            !u.downloading() && !u.installing()) {
            const Release& r = all[static_cast<std::size_t>(versionAsked_)];
            const bool older = CompareVersions(r.version, Updater::current()) < 0;
            ask("INSTALL " + r.tag + "?",
                older ? "IT IS OLDER THAN THIS ONE" : "IT IS NEWER THAN THIS ONE",
                older ? "SETTINGS IT DOES NOT KNOW MAY BE LOST; SAVES STAY" : r.name, "INSTALL",
                "NO");
            return;
        }
        // The releases: the newest first, the one running said.
        int y = kListTop;
        const int first = std::max(0, versionRow_ - (visibleRows() - 2));
        for (int i = first; i < static_cast<int>(all.size()) && y + kRowHeight <= footerTop(); ++i) {
            const Release& r = all[static_cast<std::size_t>(i)];
            const bool chosen = i == versionRow_;
            const bool running = r.tag == VersionText(Updater::current());
            if (chosen)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, r.tag, chosen ? look.white : nullptr);
            drawText(look, 100, y, dateText(r.date), look.grey);
            const std::string tag = running ? "THIS ONE" : megabytes(r.zipSize);
            drawText(look, right - textWidth(look, tag), y, tag, running ? look.gold : look.grey);
            y += kRowHeight;
        }
        if (all.empty() && !u.listing() && u.note().empty())
            note = "NONE HEARD OF YET";
        const bool pickable =
            !all.empty() && !u.busy() &&
            all[static_cast<std::size_t>(versionRow_)].tag != VersionText(Updater::current());
        drawFooter(
            look,
            {note, tone, {{V_ConfirmButton(), pickable ? "INSTALL" : ""}, {V_BackButton(), back}}});
        return;
    }

    int y = kListTop;
    const auto line = [&](const std::string& name, const std::string& value,
                          const std::uint8_t* valueTone) {
        drawText(look, 28, y, name, nullptr);
        drawText(look, right - textWidth(look, value), y, value, valueTone);
        y += kRowHeight;
    };
    line("THIS VERSION", DOOM_PSP_VERSION, look.white);
    if (u.known())
        line("NEWEST", u.latest().tag, u.newer() ? look.gold : look.white);
    else
        line("NEWEST", "NOT LOOKED FOR YET", look.grey);
    if (u.lookedOn())
        line("LOOKED", dateText(u.lookedOn()), look.grey);
    y += kRowHeight / 2;
    const std::vector<UpdateRow> rows = updateRows(u);
    updateRow_ = std::clamp(updateRow_, 0, static_cast<int>(rows.size()) - 1);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const UpdateRow row = rows[static_cast<std::size_t>(i)];
        std::string text = "CHECK FOR UPDATE";
        if (row == UpdateRow::Others)
            text = "OTHER VERSIONS";
        if (row == UpdateRow::Download)
            text = u.ready()        ? "RESTART FOR " + u.installed()
                   : u.installing() ? "PUTTING " + u.target().tag + " IN PLACE"
                                    : "DOWNLOAD " + u.latest().tag;
        const bool chosen = i == updateRow_;
        if (chosen)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, text, chosen ? look.white : nullptr);
        if (row == UpdateRow::Download && u.newer() && !u.ready() && !u.installing()) {
            const std::string size = megabytes(u.latest().zipSize);
            drawText(look, right - textWidth(look, size), y, size, look.grey);
        }
        y += kRowHeight;
    }
    y += kRowHeight / 2;
    // What is new in it: its pull requests, a line each (as many as fit).
    if (u.newer()) {
        drawText(look, 28, y, "NEW IN " + u.latest().tag + ":", look.gold);
        y += kRowHeight;
        const std::string& notes = u.latest().notes;
        std::size_t at = 0;
        while (at < notes.size() && y + kRowHeight <= footerTop()) {
            std::size_t end = notes.find('\n', at);
            if (end == std::string::npos)
                end = notes.size();
            std::string text = notes.substr(at, end - at);
            at = end + 1;
            while (!text.empty() && (text.back() == '\r' || text.back() == ' '))
                text.pop_back();
            if (text.rfind("- ", 0) == 0)
                text.erase(0, 2);
            if (text.empty())
                continue;
            drawText(look, 28, y, V_FitText(fontOn(look), upperCase(text), right - 28), look.grey);
            y += kRowHeight;
        }
    }
    const UpdateRow at = rows[static_cast<std::size_t>(updateRow_)];
    const char* action = u.busy()                  ? ""
                         : at == UpdateRow::Check  ? "CHECK"
                         : at == UpdateRow::Others ? "OPEN"
                         : u.ready()               ? "RESTART"
                                                   : "DOWNLOAD";
    drawFooter(look, {note, tone, {{V_ConfirmButton(), action}, {V_BackButton(), back}}});
}

// Screen::Update's buttons.
auto Launcher::handleUpdate(const Input& in) -> const CatalogEntry*
{
    // (While downloading: only STOP. The page stays: a game started would
    // leave the download unattended.)
    if (updater_.downloading()) {
        if (in.back) {
            updater_.stopDownload();
            sound("DSOOF");
        }
        return nullptr;
    }
    // The question, once it is in place: RESTART NOW, or LATER.
    if (restartAsked()) {
        if (in.down(in.confirm)) {
            restartForUpdate();
            restartAnswered_ = true;
        } else if (in.back) {
            restartAnswered_ = true;
            updater_.setNote(updater_.installed() + " STARTS NEXT TIME", true);
        }
        return nullptr;
    }
    const platform::PadButton cancel = in.cancel;
    const auto wifi = [this, cancel]() { return bringUpWifi(cancel); };

    if (versionsOpen_) {
        const std::vector<Release>& all = updater_.releases();
        if (versionAsked_ >= 0) {
            // INSTALL X.Y.Z? (then as an update: downloaded, put in place).
            if (in.down(in.confirm) && versionAsked_ < static_cast<int>(all.size())) {
                sound("DSPISTOL");
                updater_.startDownload(all[static_cast<std::size_t>(versionAsked_)], wifi);
                restartAnswered_ = false;
            } else if (!in.back) {
                return nullptr;
            }
            versionAsked_ = -1;
            return nullptr;
        }
        versionRow_ =
            std::clamp(versionRow_ + in.upDown, 0, std::max(0, static_cast<int>(all.size()) - 1));
        if (in.down(in.confirm) && !updater_.busy() && !all.empty() &&
            all[static_cast<std::size_t>(versionRow_)].tag != VersionText(Updater::current())) {
            sound("DSSWTCHN");
            versionAsked_ = versionRow_;
        } else if (in.back) {
            versionsOpen_ = false;
            updater_.clearNote();
        }
        return nullptr;
    }

    const std::vector<UpdateRow> rows = updateRows(updater_);
    updateRow_ = std::clamp(updateRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const UpdateRow at = rows[static_cast<std::size_t>(updateRow_)];
    if (in.down(in.confirm) && !updater_.busy()) {
        sound("DSPISTOL");
        if (at == UpdateRow::Check) {
            updater_.start(wifi);
        } else if (at == UpdateRow::Others) {
            versionsOpen_ = true;
            versionRow_ = 0;
            versionAsked_ = -1;
            updater_.startList(wifi);
        } else if (updater_.ready()) {
            restartForUpdate();
        } else {
            updater_.startDownload(wifi);
            restartAnswered_ = false;
        }
    } else if (in.back) {
        updater_.clearNote();
        screen_ = Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
