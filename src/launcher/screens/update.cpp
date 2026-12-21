// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: UPDATE's page (the work: launcher/update/updater): this
// version, the newest heard of and what is new in it; CHECK FOR UPDATE.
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
    const std::string heading = "UPDATE";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    if (restartAsked()) {
        const std::string ready = updater_.latest().tag + " IS READY";
        const std::string ask = "RESTART NOW TO PLAY IT?";
        const int y = kListTop + 3 * kRowHeight;
        drawText(look, (SCREENWIDTH - textWidth(look, ready)) / 2, y, ready, look.gold);
        drawText(look, (SCREENWIDTH - textWidth(look, ask)) / 2, y + 2 * kRowHeight, ask,
                 look.white);
        drawFooter(look, {"LATER: IT STARTS NEXT TIME (" + std::string(DOOM_PSP_VERSION) +
                              " KEPT AS DOOM, PREVIOUS)",
                          Tone::Grey,
                          {{V_ConfirmButton(), "RESTART NOW"}, {V_BackButton(), "LATER"}}});
        return;
    }
    const int right = SCREENWIDTH - 12;
    int y = kListTop;
    const auto line = [&](const std::string& name, const std::string& value,
                          const std::uint8_t* tone) {
        drawText(look, 28, y, name, nullptr);
        drawText(look, right - textWidth(look, value), y, value, tone);
        y += kRowHeight;
    };
    const Updater& u = updater_;
    line("THIS VERSION", DOOM_PSP_VERSION, look.white);
    if (u.known())
        line("NEWEST", u.latest().tag, u.newer() ? look.gold : look.white);
    else
        line("NEWEST", "NOT LOOKED FOR YET", look.grey);
    if (u.lookedOn())
        line("LOOKED", dateText(u.lookedOn()), look.grey);
    y += kRowHeight / 2;
    // The rows: CHECK FOR UPDATE; DOWNLOAD (a newer one known), RESTART
    // FOR it (put in place).
    const std::string download = u.ready()        ? "RESTART FOR " + u.latest().tag
                                 : u.installing() ? "PUTTING " + u.latest().tag + " IN PLACE"
                                 : u.newer()      ? "DOWNLOAD " + u.latest().tag
                                                  : "";
    const std::string rows[] = {"CHECK FOR UPDATE", download};
    for (int i = 0; i < 2 && !rows[i].empty(); ++i) {
        const bool chosen = i == updateRow_;
        if (chosen)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, rows[i], chosen ? look.white : nullptr);
        if (i == 1 && u.newer() && !u.ready()) {
            const std::string size = megabytes(u.total());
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
        while (at < notes.size() && y + kRowHeight <= kFooterTop) {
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
    std::string note = !u.note().empty() ? u.note() : "FROM THE GAME'S RELEASES ON GITHUB";
    if (u.downloading())
        note = "DOWNLOADING " + megabytes(u.got()) + " OF " + megabytes(u.total());
    const char* action = u.busy()          ? ""
                         : updateRow_ == 0 ? "CHECK"
                         : u.ready()       ? "RESTART"
                                           : "DOWNLOAD";
    drawFooter(
        look, {note,
               !u.good()               ? Tone::Warn
               : u.busy() || u.newer() ? Tone::Gold
                                       : Tone::Grey,
               {{V_ConfirmButton(), action}, {V_BackButton(), u.downloading() ? "STOP" : "BACK"}}});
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
            updater_.setNote(updater_.latest().tag + " STARTS NEXT TIME", true);
        }
        return nullptr;
    }
    const int rows = updater_.newer() || updater_.ready() ? 2 : 1;
    updateRow_ = std::clamp(updateRow_ + in.upDown, 0, rows - 1);
    const platform::PadButton cancel = in.cancel;
    const auto wifi = [this, cancel]() { return bringUpWifi(cancel); };
    if (in.down(in.confirm) && !updater_.busy()) {
        if (updateRow_ == 0) {
            sound("DSPISTOL");
            updater_.start(wifi);
        } else if (updater_.ready()) {
            restartForUpdate();
        } else {
            sound("DSPISTOL");
            updater_.startDownload(wifi);
        }
    } else if (in.back) {
        updater_.clearNote();
        screen_ = Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
