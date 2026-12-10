// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: MULTIPLAYER (ONLINE, HOST A GAME): its settings, the network game's
// arguments, the bots in it, the join tabs.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::netRows() const -> std::vector<NetRow>
{
    if (!setUpServer_.empty())
        return {kNetPlayers, kNetMode, kNetSkill, kNetMap};
    // (Bots play deathmatch only: none in co-op.)
    const bool bots = net_.mode != 0;
    if (net_.host && net_.offline && !bots)
        return {kNetConnection, kNetMode, kNetSkill, kNetMap};
    if (net_.host && net_.offline)
        return {kNetConnection, kNetMode, kNetSkill, kNetMap,
                kNetBot2,       kNetBot3, kNetBot4,  kNetBotSkill};
    if (net_.host) {
        // Hosting: bots in the places but the last (a person's to take).
        // (A saved game continued has its own skill and level.)
        std::vector<NetRow> rows{kNetConnection};
        if (net_.wifi)
            rows.push_back(kNetPublic);
        rows.insert(rows.end(), {kNetStart, kNetPlayers, kNetMode});
        if (net_.save < 0)
            rows.insert(rows.end(), {kNetSkill, kNetMap});
        static const NetRow kBots[] = {kNetBot2, kNetBot3, kNetBot4};
        for (int place = 2; bots && place < net_.players; ++place)
            rows.push_back(kBots[place - 2]);
        if (bots && net_.players > 2)
            rows.push_back(kNetBotSkill);
        return rows;
    }
    // Joining: the tab's (LIST: a row for each saved server).
    if (joinTab() == kTabList) {
        std::vector<NetRow> rows(std::max<std::size_t>(1, servers_.size()), kNetList);
        return rows;
    }
    return {kNetSearch};
}

auto Launcher::joinTabTitles() -> std::vector<std::string>
{
    return {std::begin(kJoinTabNames), std::end(kJoinTabNames)};
}

auto Launcher::joinTab() -> int
{
    return std::clamp(M_Settings().join_tab, 0, kJoinTabCount - 1);
}

auto Launcher::setJoinTab(int tab) -> void
{
    M_EditSettings().join_tab = tab;
    const bool wifi = tab != kTabAdHoc;
    if (wifi != net_.wifi) {
        net_.wifi = wifi;
        wifiChangedAt_ = std::max<std::uint32_t>(nowMs(), 1);
    }
    joinNote_.clear();
    netRow_ = tab == kTabList ? net_.address : 0;
}

auto Launcher::openMultiplayer(bool host) -> void
{
    screen_ = Screen::Multiplayer;
    net_.host = host;
    netRow_ = 0;
    wifiChangedAt_ = 0;
    servers_ = readServers();
    net_.address = std::clamp(net_.address, 0, std::max(0, static_cast<int>(servers_.size()) - 1));
    adding_ = false;
    net_.wifi = joinTab() != kTabAdHoc;
    if (!host) {
        // An address typed before (ONLINE's MANUAL, now LIST's
        // ADD A SERVER): kept as a server.
        if (const std::string typed = trimmed(M_Settings().join_address); !typed.empty()) {
            if (servers_.size() < kMaxServers &&
                std::none_of(servers_.begin(), servers_.end(),
                             [&](const Server& s) { return s.address == typed; }))
                servers_.push_back({D_CleanName(typed, kMaxServerName), typed});
            writeServers();
            setText(M_EditSettings().join_address, "");
        }
        // (on the tab last used)
        netRow_ = joinTab() == kTabList ? net_.address : 0;
    }
    if (net_.wifi)
        I_WifiPrepare();
    const CatalogEntry& e = entry();
    net_.episode = e.mode == commercial ? 1 : e.firstEpisode;
    net_.map = e.firstMap;
    net_.save = -1;
}

auto Launcher::changeNet(NetRow row, int turn) -> void
{
    const CatalogEntry& e = entry();
    auto cycle = [turn](int value, int low, int high) {
        const int count = high - low + 1;
        return low + ((value - low + turn) % count + count) % count;
    };
    switch (row) {
    case kNetConnection: {
        // AD-HOC, WI-FI, OFFLINE (bots), around.
        const int now = net_.offline ? 2 : net_.wifi ? 1 : 0;
        const int next = cycle(now, 0, 2);
        const bool wifi = next == 1;
        net_.offline = next == 2;
        // (Offline is a game with bots, and bots play deathmatch.)
        if (net_.offline && net_.mode == 0)
            net_.mode = 1;
        // (Hosting over a network: the last place left for a person.)
        if (!net_.offline)
            for (int slot = net_.players - 1; slot < MAXPLAYERS; ++slot)
                net_.bots[slot] = 0;
        if (wifi != net_.wifi) {
            net_.wifi = wifi;
            // (Wi-Fi AUTO: the remembered network begun once CONNECTION
            // rests on WI-FI, while the rest is chosen: bringing the
            // network up or down stalls the PSP a moment, so not at
            // every press. AD-HOC leaves it be: an ad-hoc game takes it
            // down as it starts, as leaving these screens does.)
            wifiChangedAt_ = std::max<std::uint32_t>(nowMs(), 1);
        }
        break;
    }
    case kNetBot2:
    case kNetBot3:
    case kNetBot4: {
        // NONE or a bot made (CUSTOMIZATION) not in another place.
        const int slot = 1 + (row - kNetBot2);
        const int made = static_cast<int>(bots_.size());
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
    case kNetBotSkill:
        net_.botSkill = cycle(net_.botSkill, -1, 4); // (-1: each bot's own)
        break;
    case kNetPublic:
        net_.listed = !net_.listed;
        break;
    case kNetStart: {
        // NEW GAME, then each slot with a save of this game, around.
        scanSaves(e);
        std::vector<int> choices{-1};
        for (int slot = 0; slot < SAVESLOTS; ++slot)
            if (saves_[static_cast<std::size_t>(slot)].used)
                choices.push_back(slot);
        const auto at = std::find(choices.begin(), choices.end(), net_.save);
        const int now = at == choices.end() ? 0 : static_cast<int>(at - choices.begin());
        net_.save =
            choices[static_cast<std::size_t>(cycle(now, 0, static_cast<int>(choices.size()) - 1))];
        break;
    }
    case kNetSearch:
    case kNetList:
        break;
    case kNetPlayers:
        net_.players = cycle(net_.players, 2, 4);
        // (Hosting: no bot in a place that is gone, nor in the last.)
        for (int slot = net_.players - 1; slot < MAXPLAYERS; ++slot)
            if (!net_.offline)
                net_.bots[slot] = 0;
        break;
    case kNetMode:
        net_.mode = cycle(net_.mode, 0, 2);
        break;
    case kNetSkill:
        net_.skill = cycle(net_.skill, 0, 4);
        break;
    case kNetMap:
        if (e.mode == commercial) {
            net_.map = cycle(net_.map, 1, 32);
        } else {
            // E1M1 .. E1M9, E2M1 ..: one number for both.
            const int last = lastEpisode(e);
            int index = (net_.episode - 1) * 9 + (net_.map - 1);
            index = cycle(index, 0, last * 9 - 1);
            net_.episode = index / 9 + 1;
            net_.map = index % 9 + 1;
        }
        break;
    }
}

auto Launcher::netArguments(const CatalogEntry& e) const -> std::vector<std::string>
{
    std::vector<std::string> args;
    if (net_.host && net_.offline && setUpServer_.empty()) {
        // OFFLINE: no network; the bots in their places (sys/i_net none,
        // bot/b_bot them).
        args.insert(args.end(), {"-skill", std::to_string(net_.skill + 1), "-warp"});
        if (e.mode != commercial)
            args.push_back(std::to_string(net_.episode));
        args.push_back(std::to_string(net_.map));
        if (net_.mode == 1)
            args.emplace_back("-deathmatch");
        else if (net_.mode == 2)
            args.emplace_back("-altdeath");
        for (int slot = 1; slot < MAXPLAYERS && net_.mode != 0; ++slot)
            if (net_.bots[slot] != 0) {
                const auto bot = botArguments(slot, net_.bots[slot]);
                args.insert(args.end(), bot.begin(), bot.end());
            }
        return args;
    }
    if (!net_.wifi)
        args.emplace_back("-local");
    if (!setUpServer_.empty()) {
        // Joining an empty dedicated server as its controller: what
        // HOST A GAME would host, sent as the game's settings.
        args.insert(args.end(),
                    {"-connect", setUpServer_, "-maxplayers", std::to_string(net_.players),
                     "-skill", std::to_string(net_.skill + 1), "-warp"});
        if (e.mode != commercial)
            args.push_back(std::to_string(net_.episode));
        args.push_back(std::to_string(net_.map));
        if (net_.mode == 1)
            args.emplace_back("-deathmatch");
        else if (net_.mode == 2)
            args.emplace_back("-altdeath");
        return args;
    }
    if (!net_.host) {
        if (const Server* server = net_.wifi ? chosenServer() : nullptr) {
            args.emplace_back("-connect");
            args.push_back(server->address);
        } else {
            args.emplace_back("-join");
        }
        return args;
    }
    args.insert(args.end(), {"-host", std::to_string(net_.players)});
    // (LIST ON THE INTERNET: registered with the master server, as
    // Chocolate Doom's public servers are; publishes the address.)
    if (net_.wifi && net_.listed)
        args.emplace_back("-public");
    if (net_.save >= 0) {
        // A saved game continued (its own skill and level): sent to
        // the players as they join (sys/i_net).
        args.insert(args.end(), {"-loadgame", std::to_string(net_.save)});
    } else {
        args.insert(args.end(), {"-skill", std::to_string(net_.skill + 1), "-warp"});
        if (e.mode != commercial)
            args.push_back(std::to_string(net_.episode));
        args.push_back(std::to_string(net_.map));
    }
    if (net_.mode == 1)
        args.emplace_back("-deathmatch");
    else if (net_.mode == 2)
        args.emplace_back("-altdeath");
    // The bots, each joining as a player after the host (in the order
    // of their places); one place always left for a person.
    for (int slot = 1; slot < net_.players - 1 && net_.mode != 0; ++slot)
        if (net_.bots[slot] != 0) {
            const auto bot = botArguments(slot, net_.bots[slot]);
            args.insert(args.end(), bot.begin(), bot.end());
        }
    return args;
}

auto Launcher::netArgs() const -> const std::vector<std::string>&
{
    return netArgs_;
}

auto Launcher::lastEpisode(const CatalogEntry& e) const -> int
{
    return std::max(e.mode == shareware ? 1 : e.mode == retail ? 4 : 3, e.firstEpisode);
}

auto Launcher::netMapName(const CatalogEntry& e) const -> std::string
{
    char name[16];
    if (e.mode == commercial)
        std::snprintf(name, sizeof(name), "MAP%02d", net_.map);
    else
        std::snprintf(name, sizeof(name), "E%dM%d", net_.episode, net_.map);
    return name;
}

auto Launcher::botOf(int bot) const -> const BotProfile&
{
    static const BotProfile kNone{"BOT", 2, ""};
    return bot >= 1 && bot <= static_cast<int>(bots_.size())
               ? bots_[static_cast<std::size_t>(bot - 1)]
               : kNone;
}

auto Launcher::botSkill(int bot) const -> int
{
    return std::clamp(net_.botSkill >= 0 ? net_.botSkill : botOf(bot).skill, 0, 4);
}

auto Launcher::botName(int bot) const -> std::string
{
    return botOf(bot).name;
}

auto Launcher::botArguments(int slot, int bot) const -> std::vector<std::string>
{
    std::vector<std::string> args{"-bot", std::to_string(slot + 1), botName(bot),
                                  std::to_string(botSkill(bot))};
    if (!botOf(bot).icon.empty())
        args.push_back(botOf(bot).icon);
    return args;
}

auto Launcher::drawMultiplayer(const Look& look, const std::string& ok, const std::string& backKey)
    -> void
{
    if (!net_.host && setUpServer_.empty()) {
        drawJoin(look, ok, backKey);
        return;
    }
    const CatalogEntry& e = entry();
    const bool setUp = !setUpServer_.empty();
    const std::string heading = setUp ? "SET UP THE GAME" : "HOST A GAME";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const std::string game =
        fit(look, e.title + (e.version.empty() ? "" : " (" + e.version + ")"), SCREENWIDTH - 24);
    drawText(look, (SCREENWIDTH - textWidth(look, game)) / 2, kTabsTop, game, look.white);

    const std::vector<NetRow> rows = netRows();
    int y = kListTop;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const bool selected = i == netRow_;
        const NetRow row = rows[static_cast<std::size_t>(i)];
        const char* label = "";
        std::string value;
        switch (row) {
        case kNetConnection:
            label = "CONNECTION";
            value = net_.offline ? "OFFLINE" : net_.wifi ? "WI-FI" : "AD-HOC";
            break;
        case kNetBot2:
        case kNetBot3:
        case kNetBot4: {
            static const char* const kPlayerLabels[] = {"PLAYER 2", "PLAYER 3", "PLAYER 4"};
            label = kPlayerLabels[row - kNetBot2];
            const int bot = net_.bots[1 + (row - kNetBot2)];
            value = bot == 0 ? std::string("NONE")
                             : botName(bot) + " (" + kBotSkills[botSkill(bot)] + ")";
            break;
        }
        case kNetBotSkill:
            label = "BOT SKILL";
            value =
                net_.botSkill < 0 ? "EACH BOT'S OWN" : kBotSkills[std::clamp(net_.botSkill, 0, 4)];
            break;
        case kNetPlayers:
            label = "PLAYERS";
            value = "UP TO " + std::to_string(net_.players);
            break;
        case kNetPublic:
            label = "LIST ON THE INTERNET";
            value = net_.listed ? "ON" : "OFF";
            break;
        case kNetStart:
            label = "START";
            value = net_.save < 0 ? std::string("NEW GAME") : savedGameName(e, net_.save);
            break;
        case kNetMode:
            label = "MODE";
            value = kModeNames[net_.mode];
            break;
        case kNetSkill:
            label = "SKILL";
            value = kSkillNames[net_.skill];
            break;
        case kNetMap:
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
            fit(look, "< " + value + " >", SCREENWIDTH - 12 - 28 - textWidth(look, label) - 12);
        drawText(look, SCREENWIDTH - 12 - textWidth(look, shown), y, shown,
                 selected ? look.white : look.grey);
        y += kRowHeight;
    }

    // (Above the buttons, only what went wrong: a warning on the server
    // set up, or what stopped it starting.)
    std::string note;
    if (setUp && !setUpWarning_.empty())
        note = setUpWarning_;
    else if (!status_.empty())
        note = status_;
    else if (netRow_ < static_cast<int>(rows.size()) &&
             rows[static_cast<std::size_t>(netRow_)] == kNetBotSkill)
        note =
            net_.botSkill < 0 ? "SET IN OPTIONS: CUSTOMIZATION" : "EVERY BOT PLAYS AT THIS SKILL";
    else if (netRow_ < static_cast<int>(rows.size()) &&
             rows[static_cast<std::size_t>(netRow_)] == kNetPublic)
        note = net_.listed ? "ANYONE ONLINE FINDS IT, AND YOUR ADDRESS"
                           : "ONLY WHO YOU TELL YOUR ADDRESS CAN JOIN";
    else if (netRow_ < static_cast<int>(rows.size()) &&
             rows[static_cast<std::size_t>(netRow_)] == kNetStart) {
        const bool none =
            savesScanned_ && savesOf_ == e.saveId &&
            std::none_of(saves_.begin(), saves_.end(), [](const SavedSlot& s) { return s.used; });
        note = net_.save >= 0 ? "ONLY PSP DOOM PLAYERS CAN JOIN IT"
               : none         ? "NO SAVED GAMES OF THIS GAME YET"
                              : "OR A SAVED GAME: LEFT AND RIGHT";
    }
    drawWifiStatus(look, true);
    // (Left and right change the rows: their < > say so; START hosts,
    // or joins the empty server as its host.)
    drawFooter(look, {note,
                      setUp && !setUpWarning_.empty() ? Tone::Warn : Tone::Grey,
                      {{V_BackButton(), "BACK"},
                       {PadGlyph::Start, setUp          ? "JOIN"
                                         : net_.offline ? "PLAY"
                                                        : "HOST"}}});
}

auto Launcher::drawWifiStatus(const Look& look, bool troubleOnly) const -> void
{
    if (!net_.wifi)
        return;
    const std::string wifi = I_WifiStatus();
    const bool trouble = wifi.find("DID NOT") != std::string::npos;
    if (!wifi.empty() && (trouble || !troubleOnly))
        drawText(look, kFooterEdge, kFooterTop - 10, fit(look, wifi, SCREENWIDTH - 2 * kFooterEdge),
                 wifi.find("DID NOT") != std::string::npos ? look.gold : look.grey);
}

auto Launcher::panelRows(int top) -> int
{
    return (kFooterTop - 14 - (top - 3)) / kOnlineRow;
}

auto Launcher::panelRight() -> int
{
    return SCREENWIDTH - 10;
}

auto Launcher::drawPanel(const Look& look, int top) -> void
{
    const int rows = panelRows(top);
    const int y0 = top - 3;
    const auto line = static_cast<std::uint8_t>(nearest(look.playpal, 64, 64, 64));
    for (int r = 1; r < rows; ++r)
        for (int x = kPanelLeft; x <= panelRight(); ++x)
            screens[0][(y0 + r * kOnlineRow) * SCREENWIDTH + x] = line;
}

auto Launcher::colPlayersEnd() -> int
{
    return panelRight() - 4;
}

auto Launcher::shortAddress(const std::string& address) -> std::string
{
    const std::string port = ":2342";
    if (address.size() > port.size() &&
        address.compare(address.size() - port.size(), port.size(), port) == 0)
        return address.substr(0, address.size() - port.size());
    return address;
}

auto Launcher::drawColumns(const Look& look, int y, bool games) -> void
{
    drawText(look, kColName, y, "NAME", look.gold);
    if (!games) {
        const std::string address = "ADDRESS";
        drawText(look, colPlayersEnd() - textWidth(look, address), y, address, look.gold);
        return;
    }
    drawText(look, kColAddress, y, "ADDRESS", look.gold);
    drawText(look, kColPingEnd - textWidth(look, "PING"), y, "PING", look.gold);
    drawText(look, colPlayersEnd() - textWidth(look, "PLAYERS"), y, "PLAYERS", look.gold);
}

auto Launcher::onlineHints(bool chosen, bool canPlay, const std::string& square)
    -> std::vector<V_Hint>
{
    return {{V_ConfirmButton(), "INFO", {}, !chosen},
            {PadGlyph::Square, square},
            {PadGlyph::Triangle, "SEARCH"},
            {V_BackButton(), "BACK"},
            {PadGlyph::Start, "PLAY", {}, !canPlay}};
}

auto Launcher::drawJoin(const Look& look, const std::string& ok, const std::string& backKey) -> void
{
    const std::string heading = "ONLINE";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const int tab = joinTab();
    drawTabBar(look, joinTabTitles(), tab);

    // (Before a search, nothing chosen: INFO and PLAY greyed out, as
    // in the games found; LIST's servers have INFO.)
    // (LIST: INFO asks the server chosen.)
    std::vector<Hint> hints =
        onlineHints(tab == kTabList && !servers_.empty(), false, tab == kTabList ? "ADD" : "");
    std::string note;
    if (tab == kTabList) {
        drawPanel(look, kListTop);
        drawColumns(look, kListTop, false);
        if (servers_.empty()) // (the hints below say how to add one)
            drawText(look, 24, kListTop + kOnlineRow, "NO SERVERS SAVED", look.gold);
        // (Scrolled to keep the chosen one in view.)
        const int count = static_cast<int>(servers_.size());
        const int shown = panelRows(kListTop) - 1; // (under the header)
        const int top = std::clamp(netRow_ - shown + 2, 0, std::max(0, count - shown));
        for (int r = 0; r < shown && top + r < count; ++r) {
            const int i = top + r;
            const Server& server = servers_[static_cast<std::size_t>(i)];
            const bool selected = i == netRow_;
            const int y = kListTop + (r + 1) * kOnlineRow;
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
        drawPanel(look, kListTop);
        drawColumns(look, kListTop, true);
    }
    // A search starting: its steps above the buttons (CHECKING YOUR
    // GAMES, CHECKING AD-HOC, CONNECTING TO <NETWORK>), or what went
    // wrong.
    if (!status_.empty())
        note = status_;
    else if (!joinNote_.empty())
        note = joinNote_;
    if (adding_) {
        drawAddServer(look);
        return;
    }
    drawWifiStatus(look, true);
    drawFooter(look, {note, Tone::Grey, hints});
}

// Screen::Multiplayer's buttons.
auto Launcher::handleMultiplayer(const Input& in) -> const CatalogEntry*
{
    // CONNECTION settled on WI-FI: the remembered network begun.
    if (wifiChangedAt_ != 0 && nowMs() - wifiChangedAt_ >= kWifiSettleMs) {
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
        // asks the server chosen; Square adds one; Cross, its
        // game's DETAILS); Cross and START otherwise wait for
        // a game found.
        if (row == kNetList && !servers_.empty())
            net_.address = netRow_;
        const int shoulder = in.down(platform::PadButton::RShoulder)   ? 1
                             : in.down(platform::PadButton::LShoulder) ? -1
                                                                       : 0;
        if (shoulder != 0) {
            setJoinTab((joinTab() + shoulder + kJoinTabCount) % kJoinTabCount);
            sound("DSPSTOP");
        } else if (joinTab() == kTabList && in.down(platform::PadButton::West)) {
            adding_ = true;
            addRow_ = 0;
            addServer_ = Server{};
            addNote_.clear();
            sound("DSPISTOL");
        } else if (joinTab() == kTabList && in.down(in.confirm) && chosenServer()) {
            // INFO: the server asked, its game's DETAILS shown
            // as it answers (back: LIST again).
            startBrowse(in.cancel);
            infoFromList_ = screen_ == Screen::Found;
        } else if (in.down(in.cancel)) { // (Triangle: SEARCH here, not back)
            I_WifiCancel();              // (no network game after all)
            wifiChangedAt_ = 0;
            screen_ = Screen::List;
        } else if (in.down(platform::PadButton::North)) {
            infoFromList_ = false;
            startBrowse(in.cancel); // (or why not, below)
        }
    } else if (turn) {
        changeNet(row, turn);
    }
    if (!joining && in.back && !setUpServer_.empty()) {
        setUpServer_.clear();
        screen_ = Screen::Found;
    } else if (!joining && in.back) {
        // (HOST A GAME: back to the game's DETAILS)
        I_WifiCancel(); // (no network game after all)
        wifiChangedAt_ = 0;
        openDetails();
    } else if (!joining && in.down(platform::PadButton::Start)) {
        // Host or join: the game starts with the network's
        // arguments (sys/i_net), its lobby first.
        const CatalogEntry& chosen = entry();
        if (!setUpServer_.empty())
            I_BrowseStop(true); // (Wi-Fi stays up for the game)
        M_WriteFile(choicePath().c_str(), chosen.key.data(), static_cast<int>(chosen.key.size()));
        netArgs_ = netArguments(chosen);
        // (When the game ends: hosted, back to the game's
        // DETAILS; a server set up, to ONLINE.)
        M_EditSettings().online_return = setUpServer_.empty() ? 3 : 2;
        M_SaveDefaults();
        sound("DSPISTOL");
        draw(&chosen);
        platform::video().present(screens[0]);
        AT_Frame();
        return &chosen;
    }
    return nullptr;
}

} // namespace engine::launcher
