// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: MULTIPLAYER (ONLINE, HOST A GAME): its settings, the network game's
// arguments, the bots in it, the join tabs.
//
#include "launcher/network/multiplayer.h"

namespace engine::network {

using namespace launcher;

auto Multiplayer::netRows() const -> std::vector<NetRow>
{
    if (!setUpServer_.empty())
        return {Launcher::kNetPlayers, Launcher::kNetMode, Launcher::kNetSkill, Launcher::kNetMap};
    // (Bots play deathmatch only: none in co-op.)
    const bool bots = net_.mode != 0;
    // (BOTS: offline, deathmatch or altdeath; no CONNECTION to choose.)
    if (net_.host && net_.offline)
        return {Launcher::kNetMode, Launcher::kNetSkill, Launcher::kNetMap,     Launcher::kNetBot2,
                Launcher::kNetBot3, Launcher::kNetBot4,  Launcher::kNetBotSkill};
    if (net_.host) {
        // Hosting: bots in the places but the last (a person's to take).
        // (A saved game continued has its own skill and level.)
        std::vector<NetRow> rows{Launcher::kNetConnection};
        if (net_.wifi)
            rows.push_back(Launcher::kNetPublic);
        rows.insert(rows.end(), {Launcher::kNetStart, Launcher::kNetPlayers, Launcher::kNetMode});
        if (net_.save < 0)
            rows.insert(rows.end(), {Launcher::kNetSkill, Launcher::kNetMap});
        static const NetRow kBots[] = {Launcher::kNetBot2, Launcher::kNetBot3, Launcher::kNetBot4};
        for (int place = 2; bots && place < net_.players; ++place)
            rows.push_back(kBots[place - 2]);
        if (bots && net_.players > 2)
            rows.push_back(Launcher::kNetBotSkill);
        return rows;
    }
    // Joining: the tab's (LIST: a row for each saved server).
    if (joinTab() == Launcher::kTabList) {
        std::vector<NetRow> rows(std::max<std::size_t>(1, app_.servers_.size()),
                                 Launcher::kNetList);
        return rows;
    }
    return {Launcher::kNetSearch};
}

auto Multiplayer::joinTabTitles() -> std::vector<std::string>
{
    return {std::begin(Launcher::kJoinTabNames), std::end(Launcher::kJoinTabNames)};
}

auto Multiplayer::joinTab() -> int
{
    return std::clamp(M_Settings().join_tab, 0, Launcher::kJoinTabCount - 1);
}

auto Multiplayer::setJoinTab(int tab) -> void
{
    M_EditSettings().join_tab = tab;
    const bool wifi = tab != Launcher::kTabAdHoc;
    if (wifi != net_.wifi) {
        net_.wifi = wifi;
        wifiChangedAt_ = std::max<std::uint32_t>(Launcher::nowMs(), 1);
    }
    joinNote_.clear();
    netRow_ = tab == Launcher::kTabList ? net_.address : 0;
}

auto Multiplayer::openMultiplayer(bool host, bool offline) -> void
{
    app_.screen_ = Launcher::Screen::Multiplayer;
    net_.host = host;
    net_.offline = host && offline;
    netRow_ = 0;
    wifiChangedAt_ = 0;
    app_.servers_.load();
    net_.address =
        std::clamp(net_.address, 0, std::max(0, static_cast<int>(app_.servers_.size()) - 1));
    adding_ = false;
    net_.wifi = !net_.offline && joinTab() != Launcher::kTabAdHoc;
    if (net_.offline) {
        // (Bots play deathmatch.)
        if (net_.mode == 0)
            net_.mode = 1;
    } else if (host) {
        // (Hosting over a network: the last place left for a person.)
        for (int slot = net_.players - 1; slot < MAXPLAYERS; ++slot)
            net_.bots[slot] = 0;
    }
    if (!host) {
        // An address typed before (ONLINE's MANUAL, now LIST's
        // ADD A SERVER): kept as a server.
        if (const std::string typed = trimmed(M_Settings().join_address); !typed.empty()) {
            if (app_.servers_.size() < kMaxServers &&
                std::none_of(app_.servers_.begin(), app_.servers_.end(),
                             [&](const Server& s) { return s.address == typed; }))
                app_.servers_.push_back({D_CleanName(typed, kMaxServerName), typed});
            app_.servers_.save();
            Launcher::setText(M_EditSettings().join_address, "");
        }
        // (on the tab last used)
        netRow_ = joinTab() == Launcher::kTabList ? net_.address : 0;
    }
    if (net_.wifi)
        I_WifiPrepare();
    const CatalogEntry& e = app_.entry();
    net_.episode = e.mode == commercial ? 1 : e.firstEpisode;
    net_.map = e.firstMap;
    net_.save = -1;
}

auto Multiplayer::changeNet(NetRow row, int turn) -> void
{
    const CatalogEntry& e = app_.entry();
    auto cycle = [turn](int value, int low, int high) {
        const int count = high - low + 1;
        return low + ((value - low + turn) % count + count) % count;
    };
    switch (row) {
    case Launcher::kNetConnection: {
        // AD-HOC or WI-FI (offline: BOTS, a screen of its own).
        const bool wifi = !net_.wifi;
        if (wifi != net_.wifi) {
            net_.wifi = wifi;
            // (Wi-Fi AUTO: the remembered network begun once CONNECTION
            // rests on WI-FI, while the rest is chosen: bringing the
            // network up or down stalls the PSP a moment, so not at
            // every press. AD-HOC leaves it be: an ad-hoc game takes it
            // down as it starts, as leaving these screens does.)
            wifiChangedAt_ = std::max<std::uint32_t>(Launcher::nowMs(), 1);
        }
        break;
    }
    case Launcher::kNetBot2:
    case Launcher::kNetBot3:
    case Launcher::kNetBot4: {
        // NONE or a bot made (CUSTOMIZATION) not in another place.
        const int slot = 1 + (row - Launcher::kNetBot2);
        const int made = static_cast<int>(app_.bots_.size());
        int value = std::clamp(net_.bots[slot], 0, made);
        for (int tries = 0; tries <= made; ++tries) {
            value = cycle(value, 0, made);
            bool taken = false;
            for (int other = 1; other < MAXPLAYERS; ++other)
                taken |= other != slot && value != 0 && net_.bots[other] == value;
            if (!taken)
                break;
        }
        net_.bots[slot] = value;
        break;
    }
    case Launcher::kNetBotSkill:
        net_.botSkill = cycle(net_.botSkill, -1, 4); // (-1: each bot's own)
        break;
    case Launcher::kNetPublic:
        net_.listed = !net_.listed;
        break;
    case Launcher::kNetStart: {
        // NEW GAME, then each slot with a save of this game, around.
        app_.scanSaves(e);
        std::vector<int> choices{-1};
        for (int slot = 0; slot < SAVESLOTS; ++slot)
            if (app_.saves_[static_cast<std::size_t>(slot)].used)
                choices.push_back(slot);
        const auto at = std::find(choices.begin(), choices.end(), net_.save);
        const int now = at == choices.end() ? 0 : static_cast<int>(at - choices.begin());
        net_.save =
            choices[static_cast<std::size_t>(cycle(now, 0, static_cast<int>(choices.size()) - 1))];
        break;
    }
    case Launcher::kNetSearch:
    case Launcher::kNetList:
        break;
    case Launcher::kNetPlayers:
        net_.players = cycle(net_.players, 2, 4);
        // (Hosting: no bot in a place that is gone, nor in the last.)
        for (int slot = net_.players - 1; slot < MAXPLAYERS; ++slot)
            if (!net_.offline)
                net_.bots[slot] = 0;
        break;
    case Launcher::kNetMode:
        // (BOTS: deathmatch or altdeath, the bots' modes.)
        net_.mode = cycle(net_.mode, net_.offline ? 1 : 0, 2);
        break;
    case Launcher::kNetSkill:
        net_.skill = cycle(net_.skill, 0, 4);
        break;
    case Launcher::kNetMap:
        if (e.mode == commercial) {
            net_.map = cycle(net_.map, 1, 32);
        } else {
            // E1M1 .. E1M9, E2M1 ..: one number for both.
            const int last = app_.lastEpisode(e);
            int index = (net_.episode - 1) * 9 + (net_.map - 1);
            index = cycle(index, 0, last * 9 - 1);
            net_.episode = index / 9 + 1;
            net_.map = index % 9 + 1;
        }
        break;
    }
}

auto Multiplayer::netArguments(const CatalogEntry& e) const -> std::vector<std::string>
{
    return makeNetArguments(net_, e, setUpServer_, chosenServer(), app_.bots_);
}

auto Multiplayer::netMapName(const CatalogEntry& e) const -> std::string
{
    char name[16];
    if (e.mode == commercial)
        std::snprintf(name, sizeof(name), "MAP%02d", net_.map);
    else
        std::snprintf(name, sizeof(name), "E%dM%d", net_.episode, net_.map);
    return name;
}

auto Multiplayer::drawMultiplayer(const Look& look, const std::string& ok,
                                  const std::string& backKey) -> void
{
    if (!net_.host && setUpServer_.empty()) {
        drawJoin(look, ok, backKey);
        return;
    }
    const CatalogEntry& e = app_.entry();
    const bool setUp = !setUpServer_.empty();
    const std::string game =
        fit(look, D_EntryTitle(e) + (e.version.empty() ? "" : " (" + e.version + ")"),
            V_UiWidth() - 24);
    drawText(look, (V_UiWidth() - textWidth(look, game)) / 2, Launcher::tabsTop(), game,
             look.white);

    const std::vector<NetRow> rows = netRows();
    int y = Launcher::listTop();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const bool selected = i == netRow_;
        const NetRow row = rows[static_cast<std::size_t>(i)];
        const char* label = "";
        std::string value;
        switch (row) {
        case Launcher::kNetConnection:
            label = "CONNECTION";
            value = net_.wifi ? "WI-FI" : "AD-HOC";
            break;
        case Launcher::kNetBot2:
        case Launcher::kNetBot3:
        case Launcher::kNetBot4: {
            static const char* const kPlayerLabels[] = {"PLAYER 2", "PLAYER 3", "PLAYER 4"};
            label = kPlayerLabels[row - Launcher::kNetBot2];
            const int bot = net_.bots[1 + (row - Launcher::kNetBot2)];
            value = bot == 0
                        ? std::string("NONE")
                        : app_.botName(bot) + " (" + Launcher::kBotSkills[app_.botSkill(bot)] + ")";
            break;
        }
        case Launcher::kNetBotSkill:
            label = "BOT SKILL";
            value = net_.botSkill < 0 ? "EACH BOT'S OWN"
                                      : Launcher::kBotSkills[std::clamp(net_.botSkill, 0, 4)];
            break;
        case Launcher::kNetPlayers:
            label = "PLAYERS";
            value = "UP TO " + std::to_string(net_.players);
            break;
        case Launcher::kNetPublic:
            label = "LIST ON THE INTERNET";
            value = net_.listed ? "ON" : "OFF";
            break;
        case Launcher::kNetStart:
            label = "START";
            value = net_.save < 0 ? std::string("NEW GAME") : app_.savedGameName(e, net_.save);
            break;
        case Launcher::kNetMode:
            label = "MODE";
            value = Launcher::kModeNames[net_.mode];
            break;
        case Launcher::kNetSkill:
            label = "SKILL";
            value = Launcher::kSkillNames[net_.skill];
            break;
        case Launcher::kNetMap:
            label = "START MAP";
            value = netMapName(e);
            break;
        default:
            break;
        }
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, label, selected ? look.white : nullptr);
        const std::string shown =
            fit(look, "< " + value + " >", V_UiWidth() - 12 - 28 - textWidth(look, label) - 12);
        drawText(look, V_UiWidth() - 12 - textWidth(look, shown), y, shown,
                 selected ? look.white : look.grey);
        y += kRowHeight;
    }

    // (Above the buttons, only what went wrong: a warning on the server
    // set up, or what stopped it starting.)
    std::string note;
    if (setUp && !setUpWarning_.empty())
        note = setUpWarning_;
    else if (!app_.status_.empty())
        note = app_.status_;
    else if (netRow_ < static_cast<int>(rows.size()) &&
             rows[static_cast<std::size_t>(netRow_)] == Launcher::kNetBotSkill)
        note =
            net_.botSkill < 0 ? "SET IN OPTIONS: CUSTOMIZATION" : "EVERY BOT PLAYS AT THIS SKILL";
    else if (netRow_ < static_cast<int>(rows.size()) &&
             rows[static_cast<std::size_t>(netRow_)] == Launcher::kNetPublic)
        note = net_.listed ? "ANYONE ONLINE FINDS IT, AND YOUR ADDRESS"
                           : "ONLY WHO YOU TELL YOUR ADDRESS CAN JOIN";
    else if (netRow_ < static_cast<int>(rows.size()) &&
             rows[static_cast<std::size_t>(netRow_)] == Launcher::kNetStart) {
        const bool none = app_.savesScanned_ && app_.savesOf_ == e.saveId &&
                          std::none_of(app_.saves_.begin(), app_.saves_.end(),
                                       [](const SavedSlot& s) { return s.used; });
        note = net_.save >= 0 ? "ONLY PSP DOOM PLAYERS CAN JOIN IT"
               : none         ? "NO SAVED GAMES OF THIS GAME YET"
                              : "OR A SAVED GAME: LEFT AND RIGHT";
    }
    drawWifiStatus(look, true);
    // (Left and right change the rows: their < > say so; START hosts,
    // or joins the empty server as its host.)
    Launcher::drawFooter(look, {note,
                                setUp && !setUpWarning_.empty() ? Tone::Warn : Tone::Grey,
                                {{V_BackButton(), "BACK"},
                                 {PadGlyph::Start, setUp          ? "JOIN"
                                                   : net_.offline ? "PLAY"
                                                                  : "HOST"}}});
}

auto Multiplayer::drawWifiStatus(const Look& look, bool troubleOnly) const -> void
{
    if (!net_.wifi)
        return;
    const std::string wifi = I_WifiStatus();
    const bool trouble = wifi.find("DID NOT") != std::string::npos;
    if (!wifi.empty() && (trouble || !troubleOnly))
        drawText(look, kFooterEdge, footerTop() - 10,
                 fit(look, wifi, V_UiWidth() - 2 * kFooterEdge),
                 wifi.find("DID NOT") != std::string::npos ? look.gold : look.grey);
}

auto Multiplayer::panelRows(int top) -> int
{
    return (footerTop() - 14 - (top - 3)) / Launcher::kOnlineRow;
}

auto Multiplayer::panelRight() -> int
{
    return V_UiWidth() - 10;
}

auto Multiplayer::drawPanel(const Look& look, int top) -> void
{
    const int rows = panelRows(top);
    const int y0 = top - 3;
    const auto line = static_cast<std::uint8_t>(nearest(look.playpal, 64, 64, 64));
    for (int r = 1; r < rows; ++r)
        for (int x = Launcher::kPanelLeft; x <= panelRight(); ++x)
            V_UiPut(x, y0 + r * Launcher::kOnlineRow, line);
}

auto Multiplayer::colPlayersEnd() -> int
{
    return panelRight() - 4;
}

auto Multiplayer::shortAddress(const std::string& address) -> std::string
{
    const std::string port = ":2342";
    if (address.size() > port.size() &&
        address.compare(address.size() - port.size(), port.size(), port) == 0)
        return address.substr(0, address.size() - port.size());
    return address;
}

auto Multiplayer::drawColumns(const Look& look, int y, bool games) -> void
{
    drawText(look, Launcher::kColName, y, "NAME", look.gold);
    if (!games) {
        const std::string address = "ADDRESS";
        drawText(look, colPlayersEnd() - textWidth(look, address), y, address, look.gold);
        return;
    }
    drawText(look, Launcher::kColAddress, y, "ADDRESS", look.gold);
    drawText(look, Launcher::kColPingEnd - textWidth(look, "PING"), y, "PING", look.gold);
    drawText(look, colPlayersEnd() - textWidth(look, "PLAYERS"), y, "PLAYERS", look.gold);
}

auto Multiplayer::onlineHints(bool chosen, bool canPlay, const std::string& square)
    -> std::vector<V_Hint>
{
    return {{V_ConfirmButton(), "INFO", {}, !chosen},
            {PadGlyph::Square, square},
            {PadGlyph::Triangle, "SEARCH"},
            {V_BackButton(), "BACK"},
            {PadGlyph::Start, "PLAY", {}, !canPlay}};
}

auto Multiplayer::drawJoin(const Look& look, const std::string& ok, const std::string& backKey)
    -> void
{
    const int tab = joinTab();
    Launcher::drawTabBar(look, joinTabTitles(), tab);

    // (Before a search, nothing chosen: INFO and PLAY greyed out, as
    // in the games found; LIST's servers have INFO.)
    // (LIST: INFO asks the server chosen.)
    // (Square: its own OPTIONS, every tab; LIST's ADD on SELECT.)
    std::vector<Hint> hints =
        onlineHints(tab == Launcher::kTabList && !app_.servers_.empty(), false, "OPTIONS");
    if (tab == Launcher::kTabList)
        hints.push_back({PadGlyph::Select, "ADD"});
    std::string note;
    if (tab == Launcher::kTabList) {
        drawPanel(look, Launcher::listTop());
        drawColumns(look, Launcher::listTop(), false);
        if (app_.servers_.empty()) // (the hints below say how to add one)
            drawText(look, 24, Launcher::listTop() + Launcher::kOnlineRow, "NO SERVERS SAVED",
                     look.gold);
        // (Scrolled to keep the chosen one in view.)
        const int count = static_cast<int>(app_.servers_.size());
        const int shown = panelRows(Launcher::listTop()) - 1; // (under the header)
        const int top = std::clamp(netRow_ - shown + 2, 0, std::max(0, count - shown));
        for (int r = 0; r < shown && top + r < count; ++r) {
            const int i = top + r;
            const Server& server = app_.servers_[static_cast<std::size_t>(i)];
            const bool selected = i == netRow_;
            const int y = Launcher::listTop() + (r + 1) * Launcher::kOnlineRow;
            if (selected)
                drawText(look, 14, y, ">", look.white);
            const std::string address = fit(look, server.address, 150);
            const int rightX = panelRight() - 4 - textWidth(look, address);
            drawText(look, rightX, y, address, selected ? look.white : look.grey);
            drawText(look, 24, y, fit(look, server.name, rightX - 8 - 24),
                     selected ? look.white : nullptr);
        }
    } else {
        // (Empty until △ SEARCH: the games found fill it.)
        drawPanel(look, Launcher::listTop());
        drawColumns(look, Launcher::listTop(), true);
    }
    // A search starting: its steps above the buttons (CHECKING YOUR
    // GAMES, CHECKING AD-HOC, CONNECTING TO <NETWORK>), or what went
    // wrong.
    if (!app_.status_.empty())
        note = app_.status_;
    else if (!joinNote_.empty())
        note = joinNote_;
    if (adding_) {
        drawAddServer(look);
        return;
    }
    drawWifiStatus(look, true);
    Launcher::drawFooter(look, {note, Tone::Grey, hints});
}

// Screen::Multiplayer's buttons.
auto Multiplayer::handleMultiplayer(const Input& in) -> const CatalogEntry*
{
    // CONNECTION settled on WI-FI: the remembered network begun.
    if (wifiChangedAt_ != 0 && Launcher::nowMs() - wifiChangedAt_ >= kWifiSettleMs) {
        wifiChangedAt_ = 0;
        if (net_.wifi)
            I_WifiPrepare();
    }
    const std::vector<NetRow> rows = netRows();
    if (!adding_)
        netRow_ = std::clamp(netRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const NetRow row = rows[static_cast<std::size_t>(netRow_)];
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    const bool joining = !net_.host && setUpServer_.empty();
    if (joining && adding_) {
        // LIST's ADD A SERVER (a panel): NAME and ADDRESS typed,
        // SAVE keeps it, chosen; Circle leaves it.
        addRow_ = std::clamp(addRow_ + in.upDown, 0, 2);
        if (in.down(in.cancel)) {
            adding_ = false;
        } else if (in.down(in.confirm)) {
            addServer();
        }
    } else if (joining) {
        // ONLINE: L and R the tab; Triangle searches (LIST:
        // asks the server chosen; SELECT adds one; Cross, its
        // game's DETAILS); Square, its own OPTIONS (the player,
        // servers, quick chat, Wi-Fi); Cross and START otherwise
        // wait for a game found.
        if (row == Launcher::kNetList && !app_.servers_.empty())
            net_.address = netRow_;
        const int shoulder = in.down(platform::PadButton::RShoulder)   ? 1
                             : in.down(platform::PadButton::LShoulder) ? -1
                                                                       : 0;
        if (shoulder != 0) {
            setJoinTab((joinTab() + shoulder + Launcher::kJoinTabCount) % Launcher::kJoinTabCount);
            app_.sound("DSPSTOP");
        } else if (in.down(platform::PadButton::West)) {
            app_.screen_ = Launcher::Screen::Player; // (back: here)
        } else if (joinTab() == Launcher::kTabList && in.down(platform::PadButton::Select)) {
            adding_ = true;
            addRow_ = 0;
            addServer_ = Server{};
            addNote_.clear();
            app_.sound("DSPISTOL");
        } else if (joinTab() == Launcher::kTabList && in.down(in.confirm) && chosenServer()) {
            // INFO: the server asked, its game's DETAILS shown
            // as it answers (back: LIST again).
            startBrowse(in.cancel);
            infoFromList_ = app_.screen_ == Launcher::Screen::Found;
        } else if (in.down(in.cancel)) { // (Triangle: SEARCH here, not back)
            I_WifiCancel();              // (no network game after all)
            wifiChangedAt_ = 0;
            app_.screen_ = Launcher::Screen::List;
        } else if (in.down(platform::PadButton::North)) {
            infoFromList_ = false;
            startBrowse(in.cancel); // (or why not, below)
        }
    } else if (turn) {
        changeNet(row, turn);
    }
    if (!joining && in.back && !setUpServer_.empty()) {
        setUpServer_.clear();
        app_.screen_ = Launcher::Screen::Found;
    } else if (!joining && in.back) {
        // (HOST A GAME, BOTS: back to the game's DETAILS)
        I_WifiCancel(); // (no network game after all)
        wifiChangedAt_ = 0;
        app_.openDetails();
    } else if (!joining && in.down(platform::PadButton::Start)) {
        // Host or join: the game starts with the network's
        // arguments (sys/i_net), its lobby first.
        const CatalogEntry& chosen = app_.entry();
        if (!setUpServer_.empty())
            I_BrowseStop(true); // (Wi-Fi stays up for the game)
        app_.netArgs_ = netArguments(chosen);
        // (When the game ends: hosted, back to the game's
        // DETAILS; a server set up, to ONLINE.)
        M_EditSettings().online_return = setUpServer_.empty() ? 3 : 2;
        M_SaveDefaults();
        app_.showStarting(chosen);
        return &chosen;
    }
    return nullptr;
}

auto Multiplayer::addServer() -> void
{
    if (addRow_ == 0) {
        std::string name = addServer_.name;
        if (app_.typeText("SERVER'S NAME", name, kMaxServerName))
            addServer_.name = D_CleanName(name, kMaxServerName);
        addNote_.clear();
        return;
    }
    if (addRow_ == 1) {
        std::string address = addServer_.address;
        if (app_.typeText("ITS ADDRESS (AND :PORT IF NOT 2342)", address, 64,
                          platform::Input::TextKind::Address))
            addServer_.address = trimmed(address);
        addNote_.clear();
        return;
    }
    if (addServer_.address.empty()) {
        addNote_ = "TYPE ITS ADDRESS FIRST";
        return;
    }
    Server server = addServer_;
    if (server.name.empty())
        server.name = D_CleanName(server.address, kMaxServerName);
    app_.putFirst(server);
    netRow_ = 0;
    adding_ = false;
    app_.sound("DSPISTOL");
}

auto Multiplayer::chosenServer() const -> const Server*
{
    return joinTab() == Launcher::kTabList && net_.address >= 0 &&
                   net_.address < static_cast<int>(app_.servers_.size())
               ? &app_.servers_[static_cast<std::size_t>(net_.address)]
               : nullptr;
}

auto Multiplayer::drawAddServer(const Look& look) -> void
{
    const int kLeft = (V_UiWidth() - 260) / 2, kRight = kLeft + 260;
    constexpr int kTop = 56, kBottom = 140;
    const std::uint8_t* dark = &look.colormap[28 * 256];
    V_UiRemap(kLeft + 1, kTop + 1, kRight - kLeft - 2, kBottom - kTop - 2, dark);
    V_UiFill(kLeft, kTop, kRight - kLeft, 1, look.whiteIndex);
    V_UiFill(kLeft, kBottom - 1, kRight - kLeft, 1, look.whiteIndex);
    V_UiFill(kLeft, kTop, 1, kBottom - kTop, look.whiteIndex);
    V_UiFill(kRight - 1, kTop, 1, kBottom - kTop, look.whiteIndex);
    const std::string title = "ADD A SERVER";
    drawText(look, (V_UiWidth() - textWidth(look, title)) / 2, kTop + 6, title, look.gold);
    const std::pair<const char*, std::string> rows[] = {
        {"NAME", addServer_.name},
        {"ADDRESS", addServer_.address},
    };
    int y = kTop + 22;
    for (int i = 0; i < 2; ++i, y += kRowHeight) {
        const bool selected = i == addRow_;
        if (selected)
            drawText(look, kLeft + 6, y, ">", look.white);
        drawText(look, kLeft + 16, y, rows[i].first, selected ? look.white : nullptr);
        // (typed: a pencil)
        const int right = kRight - 10 - 12;
        const std::string value = fit(look, rows[i].second.empty() ? "-" : rows[i].second,
                                      right - (kLeft + 16) - textWidth(look, rows[i].first) - 10);
        drawText(look, right - textWidth(look, value), y, value, selected ? look.white : look.grey);
        Launcher::drawPencil(look, kRight - 10 - 9, y);
    }
    y += kRowHeight / 2;
    const bool selected = addRow_ == 2;
    if (selected)
        drawText(look, kLeft + 6, y, ">", look.white);
    drawText(look, kLeft + 16, y, "SAVE", selected ? look.gold : nullptr);
    const std::string note = !addNote_.empty()         ? addNote_
                             : addServer_.name.empty() ? "NO NAME: NAMED BY ITS ADDRESS"
                                                       : "";
    drawText(look, (V_UiWidth() - textWidth(look, fit(look, note, 240))) / 2, kBottom - 14,
             fit(look, note, 240), addNote_.empty() ? look.grey : look.gold);
    Launcher::drawFooter(
        look, {"",
               Tone::Grey,
               {{V_ConfirmButton(), addRow_ == 2 ? "SAVE" : "TYPE"}, {V_BackButton(), "CANCEL"}}});
}

} // namespace engine::network
