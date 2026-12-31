// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: MULTIPLAYER: the player's name and icon.
//
#include "launcher/launcher_class.h"
#include "launcher/network/multiplayer.h"

namespace engine::launcher {

auto Launcher::nameShown() -> std::string
{
    const std::string typed = D_CleanName(M_Settings().player_name);
    return typed.empty() ? D_PlayerName() : typed; // (else the PSP's nickname)
}

auto Launcher::typeName() -> void
{
    std::string name = M_Settings().player_name;
    if (!typeText("YOUR NAME (EMPTY: THE SYSTEM'S)", name, kMaxPlayerName))
        return;
    setText(M_EditSettings().player_name, D_CleanName(name));
}

auto Launcher::iconFiles() -> std::vector<std::string>
{
    std::vector<std::string> files;
    for (const std::string& name : platform::fileSystem().list(Installation::iconsFolder())) {
        // (not hidden files: macOS leaves ._name.png beside each)
        if (name.size() > 4 && name[0] != '.' &&
            strcasecmp(name.c_str() + name.size() - 4, ".png") == 0)
            files.push_back("icons/" + name);
    }
    std::sort(files.begin(), files.end());
    return files;
}

auto Launcher::nextIcon(const std::string& icon, int turn) -> std::string
{
    std::vector<std::string> choices{""};
    const auto files = iconFiles();
    choices.insert(choices.end(), files.begin(), files.end());
    const auto found = std::find(choices.begin(), choices.end(), icon);
    const int count = static_cast<int>(choices.size());
    const int at = found == choices.end() ? 0 : static_cast<int>(found - choices.begin());
    return choices[static_cast<std::size_t>(((at + turn) % count + count) % count)];
}

auto Launcher::changeIcon(int turn) -> void
{
    setText(M_EditSettings().player_icon, nextIcon(M_Settings().player_icon, turn));
}

auto Launcher::iconName(const Look& look, const std::string& chosen) -> std::string
{
    if (chosen.empty())
        return "NONE"; // (the colour's head)
    std::string name = upperName(chosen);
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".PNG") == 0)
        name.resize(name.size() - 4); // (the name alone)
    return name + (iconPreview(look, chosen) ? "" : " (MISSING)");
}

auto Launcher::iconPreview(const Look& look, const std::string& chosen)
    -> const std::vector<std::uint8_t>*
{
    if (chosen.empty() || look.playpal.size() < 768)
        return nullptr;
    const std::string key = chosen + "|" + std::to_string(reinterpret_cast<std::uintptr_t>(&look));
    auto found = iconPreviews_.find(key);
    if (found == iconPreviews_.end()) {
        std::vector<std::uint8_t> patch;
        auto file = platform::fileSystem().open(platform::fileSystem().saveDirectory() + chosen,
                                                platform::File::Mode::Read);
        PlayerIcon icon;
        if (file && file->size() <= (4 << 20)) {
            std::vector<std::uint8_t> png(static_cast<std::size_t>(file->size()));
            if (file->readExact(png.data(), png.size()) &&
                D_IconFromPng(png.data(), png.size(), look.playpal.data(), icon))
                patch = D_IconPatch(icon);
        }
        found = iconPreviews_.emplace(key, std::move(patch)).first;
    }
    return found->second.empty() ? nullptr : &found->second;
}

auto Launcher::drawPlayer(const Look& look, const std::string& ok, const std::string& backKey,
                          const std::string& change) -> void
{
    // (ONLINE's OPTIONS tab: under ONLINE's tabs.)
    drawTabBar(look, network::Multiplayer::joinTabTitles(), kTabOptions);
    const int right = V_UiWidth() - 12 - kIconWidth - 6;
    static const char* const kLabels[kPlayerRows] = {
        "YOUR NAME", "YOUR ICON", "SERVERS", "QUICK CHAT", "BOTS", "NET STATS", "WI-FI"};
    for (int i = 0; i < kPlayerRows; ++i) {
        const int y = listTop() + i * kRowHeight;
        const bool selected = i == player_;
        const char* label = kLabels[i];
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, label, selected ? look.white : nullptr);
        const int room = right - 28 - textWidth(look, label) - 12;
        if (i == kPlayerName) {
            const std::string name = fit(look, nameShown(), room - 14);
            const int x = right - 10 - textWidth(look, name);
            drawText(look, x, y, name, selected ? look.white : look.grey);
            drawPencil(look, right - 9, y);
        } else if (i == kPlayerIcon) {
            const std::string value =
                fit(look, "< " + iconName(look, M_Settings().player_icon) + " >", room);
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        } else if (i == kPlayerServers) {
            const std::size_t count = ServerList::read().size();
            const std::string value = count ? std::to_string(count) + " SAVED" : "NONE YET";
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        } else if (i == kPlayerQuickChat) {
            const std::string value = std::to_string(M_QuickChat(false).size()) + " CO-OP, " +
                                      std::to_string(M_QuickChat(true).size()) + " DM";
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        } else if (i == kPlayerBots) {
            const std::string value =
                bots_.empty() ? "NONE YET" : std::to_string(bots_.size()) + " MADE";
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        } else if (i == kPlayerNetStats) {
            const std::string value =
                std::string("< ") + (M_Settings().net_stats ? "ON" : "OFF") + " >";
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        } else {
            const std::string remembered = upperCase(M_Settings().wifi_name);
            const std::string value = fit(look,
                                          std::string("< ") +
                                              (M_Settings().wifi_ask ? "ASK"
                                               : remembered.empty()  ? "AUTO"
                                                                     : "AUTO: " + remembered) +
                                              " >",
                                          room);
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        }
    }
    if (const auto* preview = iconPreview(look, M_Settings().player_icon))
        drawPatch(*preview, V_UiWidth() - 12 - kIconWidth, listTop() - 2, nullptr);
    static const char* const kNotes[kPlayerRows] = {"",
                                                    "A PNG FROM ICONS/, SHOWN IN GAMES",
                                                    "SERVERS YOU JOIN, BY NAME",
                                                    "YOUR MESSAGES, FOR CO-OP AND DEATHMATCH",
                                                    "THE BOTS YOU PLAY WITH: NAME, ICON, SKILL",
                                                    "PING AND PACKETS, TOP RIGHT, ONLINE",
                                                    ""};
    const std::string remembered = upperCase(M_Settings().wifi_name);
    const std::string note =
        player_ == kPlayerName ? "OTHERS SEE IT. ID " + D_PlayerIdText()
        : player_ == kPlayerWifi
            ? (M_Settings().wifi_ask ? std::string("THE SYSTEM'S DIALOG EVERY TIME")
               : remembered.empty()  ? std::string("THE NETWORK YOU USE NEXT, THEN NO DIALOG")
                                     : "CONNECTS TO " + remembered + ", NO DIALOG")
            : kNotes[player_];
    const bool changes =
        player_ == kPlayerIcon || player_ == kPlayerNetStats || player_ == kPlayerWifi;
    drawFooter(look, {note,
                      Tone::Grey,
                      {{PadGlyph::LeftRight, changes ? "CHANGE" : ""},
                       {V_ConfirmButton(), player_ == kPlayerName   ? "EDIT"
                                           : player_ == kPlayerWifi ? "CHOOSE"
                                           : changes                ? ""
                                                                    : "OPEN"},
                       {V_BackButton(), "BACK"}}});
}

// Screen::Player's buttons.
auto Launcher::handlePlayer(const Input& in) -> const CatalogEntry*
{
    // ONLINE's OPTIONS (its tab): YOUR NAME (Cross: the keyboard), YOUR
    // ICON (left/right); SERVERS, QUICK CHAT and BOTS open their screens;
    // L and R ONLINE's tabs.
    const int shoulder = in.down(platform::PadButton::RShoulder)   ? 1
                         : in.down(platform::PadButton::LShoulder) ? -1
                                                                   : 0;
    if (shoulder != 0) {
        M_SaveDefaults();
        multiplayer_->setJoinTab((network::Multiplayer::joinTab() + shoulder + kJoinTabCount) %
                                 kJoinTabCount);
        sound("DSPSTOP");
        return nullptr;
    }
    player_ = std::clamp(player_ + in.upDown, 0, kPlayerRows - 1);
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                     : in.down(in.confirm)                ? 1
                                                          : 0;
    const bool open = in.down(in.confirm) || in.down(platform::PadButton::Start);
    if (player_ == kPlayerName && in.down(in.confirm)) {
        typeName();
    } else if (player_ == kPlayerServers && open) {
        servers_.load();
        serverRow_ = 0;
        deleteArmed_ = -1;
        screen_ = Screen::Servers;
    } else if (player_ == kPlayerQuickChat && open) {
        chatRow_ = 0;
        deleteArmed_ = -1;
        screen_ = Screen::QuickChat;
    } else if (player_ == kPlayerBots && open) {
        bots_.load();
        botRow_ = 0;
        deleteArmed_ = -1;
        screen_ = Screen::Customize;
    } else if (player_ == kPlayerNetStats && turn) {
        M_EditSettings().net_stats = !M_Settings().net_stats;
        sound("DSSTNMOV");
    } else if (player_ == kPlayerWifi && in.down(in.confirm)) {
        openWifi();
    } else if (player_ == kPlayerWifi && turn) {
        M_EditSettings().wifi_ask = !M_Settings().wifi_ask;
        sound("DSSTNMOV");
    } else if (player_ == kPlayerIcon && turn) {
        changeIcon(turn);
        sound("DSSTNMOV");
    }
    if (in.back) {
        M_SaveDefaults();
        I_WifiCancel();         // (no network game after all)
        screen_ = Screen::List; // (ONLINE's tab: back to the list, as the others)
    }
    return nullptr;
}

} // namespace engine::launcher
