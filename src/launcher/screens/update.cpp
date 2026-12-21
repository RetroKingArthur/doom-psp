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

auto Launcher::drawUpdate(const Look& look) -> void
{
    const std::string heading = "UPDATE";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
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
    drawText(look, 18, y, ">", look.white);
    drawText(look, 28, y, "CHECK FOR UPDATE", look.white);
    y += kRowHeight * 3 / 2;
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
    const std::string note = !u.note().empty() ? u.note() : "FROM THE GAME'S RELEASES ON GITHUB";
    drawFooter(look, {note,
                      !u.good()               ? Tone::Warn
                      : u.busy() || u.newer() ? Tone::Gold
                                              : Tone::Grey,
                      {{V_ConfirmButton(), u.busy() ? "" : "CHECK"}, {V_BackButton(), "BACK"}}});
}

// Screen::Update's buttons.
auto Launcher::handleUpdate(const Input& in) -> const CatalogEntry*
{
    if (in.down(in.confirm) && !updater_.busy()) {
        sound("DSPISTOL");
        const platform::PadButton cancel = in.cancel;
        updater_.start([this, cancel]() { return bringUpWifi(cancel); });
    } else if (in.back) {
        updater_.clearNote();
        screen_ = Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
