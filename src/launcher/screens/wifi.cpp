// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: WI-FI: the saved connections, the one used.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::wifiRows() const -> std::vector<int>
{
    std::vector<int> rows;
    for (std::size_t i = 0; i < wifiNames_.size(); ++i)
        if (!wifiNames_[i].empty())
            rows.push_back(static_cast<int>(i) + 1);
    rows.push_back(0);
    return rows;
}

auto Launcher::openWifi() -> void
{
    platform::Network* network = platform::network();
    wifiNames_ = network ? network->connectionNames() : std::vector<std::string>();
    screen_ = Screen::Wifi;
    wifiRow_ = 0;
    // (On the one in use.)
    const std::vector<int> rows = wifiRows();
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const bool inUse = rows[r] == 0 ? M_Settings().wifi_ask != 0
                                        : !M_Settings().wifi_ask &&
                                              wifiNames_[static_cast<std::size_t>(rows[r] - 1)] ==
                                                  M_Settings().wifi_name;
        if (inUse)
            wifiRow_ = static_cast<int>(r);
    }
}

auto Launcher::drawWifi(const Look& look, const std::string& ok, const std::string& backKey) -> void
{
    const std::string heading = "WI-FI";
    drawText(look, (V_UiWidth() - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const std::vector<int> rows = wifiRows();
    if (rows.size() == 1)
        drawText(look, 28, kListTop - kRowHeight, "NO SAVED CONNECTIONS ON THIS PSP", look.gold);
    for (int r = 0; r < static_cast<int>(rows.size()) && r < visibleRows(); ++r) {
        const int number = rows[static_cast<std::size_t>(r)];
        const int y = kListTop + r * kRowHeight + (number == 0 ? kRowHeight / 2 : 0);
        const bool selected = r == wifiRow_;
        const std::string name = number > 0
                                     ? upperCase(wifiNames_[static_cast<std::size_t>(number - 1)])
                                     : "ASK EVERY TIME";
        const bool inUse = number == 0 ? M_Settings().wifi_ask != 0
                                       : !M_Settings().wifi_ask &&
                                             wifiNames_[static_cast<std::size_t>(number - 1)] ==
                                                 M_Settings().wifi_name;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        const std::string mark = inUse ? "IN USE" : "";
        const int markX = V_UiWidth() - 12 - textWidth(look, mark);
        if (inUse)
            drawText(look, markX, y, mark, look.gold);
        drawText(look, 28, y, fit(look, name, markX - 8 - 28), selected ? look.white : nullptr);
    }
    const std::string remembered = upperCase(M_Settings().wifi_name);
    const std::string note = M_Settings().wifi_ask ? std::string("THE SYSTEM'S DIALOG EVERY TIME")
                             : remembered.empty()
                                 ? std::string("THE ONE CHOSEN NEXT IN THE DIALOG IS KEPT")
                                 : "CONNECTS TO " + remembered + ", NO DIALOG";
    drawFooter(look, {note,
                      Tone::Grey,
                      {{PadGlyph::Square, *M_Settings().wifi_name ? "FORGET" : ""},
                       {V_ConfirmButton(), "USE IT"},
                       {V_BackButton(), "BACK"}}});
}

// Screen::Wifi's buttons.
auto Launcher::handleWifi(const Input& in) -> const CatalogEntry*
{
    // WI-FI: Cross uses the connection (or ASK EVERY TIME),
    // Square forgets the one remembered.
    const std::vector<int> rows = wifiRows();
    wifiRow_ = std::clamp(wifiRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const int number = rows[static_cast<std::size_t>(wifiRow_)];
    if (in.down(in.confirm)) {
        if (number > 0) {
            setText(M_EditSettings().wifi_name, wifiNames_[static_cast<std::size_t>(number - 1)]);
            M_EditSettings().wifi_ask = 0;
        } else {
            M_EditSettings().wifi_ask = 1;
        }
        sound("DSPISTOL");
    } else if (in.down(platform::PadButton::West) && *M_Settings().wifi_name) {
        setText(M_EditSettings().wifi_name, "");
        M_EditSettings().wifi_ask = 0;
        sound("DSSTNMOV");
    }
    if (in.back) {
        M_SaveDefaults();
        screen_ = Screen::Player;
    }
    return nullptr;
}

} // namespace engine::launcher
