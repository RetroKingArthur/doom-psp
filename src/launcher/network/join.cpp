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
        // (A saved game continued has its own skill and level.) ONLINE's
        // HOST: its GAME first.
        std::vector<NetRow> rows;
        if (hostTabShown())
            rows.push_back(Launcher::kNetGame);
        rows.push_back(Launcher::kNetConnection);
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
    return {Launcher::kNetSearch}; // (joining: the tab's search)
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
    // OPTIONS: its own screen (Screen::Player), under the same tabs.
    app_.screen_ =
        tab == Launcher::kTabOptions ? Launcher::Screen::Player : Launcher::Screen::Multiplayer;
    if (tab == Launcher::kTabOptions)
        return;
    // HOST: over the connection of the tab it came from (AD-HOC's, or
    // Wi-Fi), its CONNECTION changing it there.
    const bool hosting = tab == Launcher::kTabHost;
    if (hosting && !net_.host)
        hostReady();
    net_.host = hosting;
    const bool wifi = hosting ? net_.wifi : tab != Launcher::kTabAdHoc;
    if (wifi != net_.wifi) {
        net_.wifi = wifi;
        wifiChangedAt_ = std::max<std::uint32_t>(Launcher::nowMs(), 1);
    }
    joinNote_.clear();
    netRow_ = 0;
}

auto Multiplayer::gameEntry() const -> const CatalogEntry&
{
    if (!hostTabShown())
        return app_.entry();
    const CatalogEntry* first = nullptr;
    for (const Row& row : app_.allRows_)
        for (const CatalogEntry* e : row.versions) {
            if (e->needs)
                continue;
            if (e->key == M_Settings().host_game)
                return *e;
            if (!first)
                first = e;
        }
    return first ? *first : app_.entry();
}

auto Multiplayer::hostPicks() const -> std::vector<Launcher::Pick>
{
    std::vector<Launcher::Pick> picks;
    const std::string chosen = gameEntry().key;
    for (const Row& row : app_.allRows_)
        for (const CatalogEntry* e : row.versions) {
            if (e->needs)
                continue;
            Launcher::Pick p;
            p.name = D_EntryTitle(*e) + (e->version.empty() ? "" : " (" + e->version + ")");
            p.on = e->key == chosen;
            p.value = p.on ? "ON" : "";
            p.picture = "g" + e->key;
            p.files = Launcher::gameFiles(*e);
            p.title = p.name;
            p.details = {app_.groupOf(e->key), e->detail};
            p.note = "THE GAME YOU HOST";
            picks.push_back(std::move(p));
        }
    return picks;
}

auto Multiplayer::drawHostPicks(const Look& look) -> void
{
    // GAMES, MAPS, MODS: the game hosted, its level pack, its mods (the
    // game's own choices, as its INFO's MAPS and MODS set them).
    Launcher::drawTabBar(look, {"GAMES", "MAPS", "MODS"}, pickTab_);
    const CatalogEntry& e = gameEntry();
    const CatalogEntry& plain = app_.plainOf(e.key);
    std::vector<Launcher::Pick> picks;
    int* at = &gamePick_;
    const char* action = "CHOOSE";
    const char* none = "NO GAME HERE PLAYS";
    if (pickTab_ == kPickGame) {
        picks = hostPicks();
    } else if (pickTab_ == kPickMaps) {
        picks = app_.mapPicks(plain, e.levelPack.key);
        at = &mapPick_;
        none = "";
        if (picks.size() == 1) // (only the game's own)
            none =
                plain.takesMaps ? "NO LEVEL PACKS FOR THIS GAME" : "THIS GAME'S LEVELS ARE ITS OWN";
    } else {
        picks = app_.modPicks(plain, app_.modChoices_.of(e.key));
        at = &modPick_;
        action = "ON/OFF";
        none = "NO GAMEPLAY MODS FOUND (SELECT ON THE LIST: MODS)";
    }
    std::string note;
    bool can = false;
    if (picks.empty() || (pickTab_ == kPickMaps && picks.size() == 1)) {
        drawText(look, 28, Launcher::listTop(), none, look.grey);
    } else {
        app_.drawPicks(look, picks, *at);
        const Launcher::Pick& p = picks[static_cast<std::size_t>(*at)];
        note = p.note;
        can = p.can;
    }
    Launcher::drawFooter(
        look,
        {note, Tone::Grey, {{V_ConfirmButton(), can ? action : ""}, {V_BackButton(), "BACK"}}});
}

auto Multiplayer::handleHostPicks(const Input& in) -> void
{
    // L and R the tab; Cross picks (MODS: on or off, left and right
    // too); back closes the lists.
    const int shoulder = in.down(platform::PadButton::RShoulder)   ? 1
                         : in.down(platform::PadButton::LShoulder) ? -1
                                                                   : 0;
    if (shoulder != 0) {
        pickTab_ = (pickTab_ + shoulder + kPickTabs) % kPickTabs;
        app_.sound("DSPSTOP");
        return;
    }
    if (in.back) {
        pickingGame_ = false;
        app_.sound("DSSWTCHN");
        return;
    }
    const CatalogEntry& e = gameEntry();
    const std::string key = e.key;
    const CatalogEntry& plain = app_.plainOf(key);
    if (pickTab_ == kPickGame) {
        const int picked = app_.pickedFrom(in, hostPicks(), gamePick_);
        if (picked < 0)
            return;
        int i = 0;
        for (const Row& r : app_.allRows_)
            for (const CatalogEntry* g : r.versions)
                if (!g->needs && i++ == picked)
                    setHostGame(*g);
        mapPick_ = modPick_ = 0;
        app_.sound("DSPISTOL");
    } else if (pickTab_ == kPickMaps) {
        const std::vector<const CatalogMaps*> rows = app_.mapRows(plain);
        if (rows.size() == 1)
            return;
        const int picked = app_.pickedFrom(in, app_.mapPicks(plain, e.levelPack.key), mapPick_);
        if (picked < 0)
            return;
        const CatalogMaps* m = rows[static_cast<std::size_t>(picked)];
        app_.modChoices_.setMaps(key, m ? m->key : "");
        app_.modChoices_.save();
        app_.applyChoices(key);
        setHostGame(gameEntry()); // (its first level, the pack's)
        app_.sound("DSSTNMOV");
    } else {
        const int picked =
            app_.pickedFrom(in, app_.modPicks(plain, app_.modChoices_.of(key)), modPick_, true);
        if (picked < 0)
            return;
        const CatalogMod& mod = *app_.modRows(plain)[static_cast<std::size_t>(picked)];
        const bool on = !app_.modChoices_.isOn(key, mod.key);
        app_.modChoices_.set(key, mod.key, on);
        app_.modChoices_.save();
        app_.applyChoices(key);
        app_.sound("DSSTNMOV");
    }
}

auto Multiplayer::setHostGame(const CatalogEntry& e) -> void
{
    Launcher::setText(M_EditSettings().host_game, e.key);
    // (Its own first level, a new game.)
    net_.episode = e.mode == commercial ? 1 : e.firstEpisode;
    net_.map = e.firstMap;
    net_.save = -1;
}

auto Multiplayer::hostReady() -> void
{
    // (Hosting over a network: the last place left for a person.)
    for (int slot = net_.players - 1; slot < MAXPLAYERS; ++slot)
        net_.bots[slot] = 0;
    netRow_ = 0;
    const CatalogEntry& e = gameEntry();
    net_.episode = e.mode == commercial ? 1 : e.firstEpisode;
    net_.map = e.firstMap;
    net_.save = -1;
}

auto Multiplayer::openBots() -> void
{
    // (As openMultiplayer for BOTS, INFO's screen kept.)
    const Launcher::Screen screen = app_.screen_;
    openMultiplayer(true, true);
    app_.screen_ = screen;
}

auto Multiplayer::drawBots(const Look& look) -> void
{
    botsTab_ = true;
    drawMultiplayer(look, "", "");
    botsTab_ = false;
}

auto Multiplayer::handleBots(const Input& in) -> const CatalogEntry*
{
    const std::vector<NetRow> rows = netRows();
    netRow_ = std::clamp(netRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    if (turn) {
        changeNet(rows[static_cast<std::size_t>(netRow_)], turn);
        app_.sound("DSSTNMOV");
    }
    if (!in.down(platform::PadButton::Start) || app_.entry().needs)
        return nullptr;
    // A game with bots, offline (back to this tab when it ends).
    const CatalogEntry& chosen = app_.entry();
    app_.netArgs_ = netArguments(chosen);
    M_EditSettings().online_return = 3;
    M_SaveDefaults();
    app_.showStarting(chosen);
    return &chosen;
}

auto Multiplayer::openMultiplayer(bool host, bool offline) -> void
{
    app_.screen_ = Launcher::Screen::Multiplayer;
    // (ONLINE: on its tab last used, HOST's too.)
    net_.host = host || joinTab() == Launcher::kTabHost;
    net_.offline = host && offline;
    netRow_ = 0;
    wifiChangedAt_ = 0;
    app_.servers_.load();
    net_.address =
        std::clamp(net_.address, 0, std::max(0, static_cast<int>(app_.servers_.size()) - 1));
    net_.wifi = !net_.offline && joinTab() != Launcher::kTabAdHoc;
    if (net_.offline) {
        // (Bots play deathmatch.)
        if (net_.mode == 0)
            net_.mode = 1;
    } else if (net_.host) {
        hostReady();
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
        netRow_ = 0; // (on the tab last used)
    }
    if (net_.wifi)
        I_WifiPrepare();
    pickingGame_ = false;
    filtering_ = false;
    if (!host && joinTab() == Launcher::kTabOptions)
        app_.screen_ = Launcher::Screen::Player; // (OPTIONS: last used)
    const CatalogEntry& e = gameEntry();
    net_.episode = e.mode == commercial ? 1 : e.firstEpisode;
    net_.map = e.firstMap;
    net_.save = -1;
}

auto Multiplayer::changeNet(NetRow row, int turn) -> void
{
    const CatalogEntry& e = gameEntry();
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
        // NONE or a bot made (ONLINE's OPTIONS: BOTS) not in another place.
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
    case Launcher::kNetGame: // (Cross: its list)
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
    return makeNetArguments(net_, e, setUpServer_, nullptr, app_.bots_);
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
    const CatalogEntry& e = gameEntry();
    const bool setUp = !setUpServer_.empty();
    const bool hostTab = hostTabShown();
    const std::string game =
        fit(look, D_EntryTitle(e) + (e.version.empty() ? "" : " (" + e.version + ")"),
            V_UiWidth() - 24);
    int y = Launcher::listTop();
    if (hostTab) {
        // ONLINE's HOST: under its tabs, its rows (GAME first; its list
        // over them while open).
        if (pickingGame_) {
            drawHostPicks(look);
            return;
        }
        Launcher::drawTabBar(look, joinTabTitles(), joinTab());
    } else if (botsTab_) {
        y = Launcher::titledTop(); // (INFO's tabs and title over it)
    } else {
        drawText(look, (V_UiWidth() - textWidth(look, game)) / 2, Launcher::tabsTop(), game,
                 look.white);
    }

    const std::vector<NetRow> rows = netRows();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const bool selected = i == netRow_;
        const NetRow row = rows[static_cast<std::size_t>(i)];
        const char* label = "";
        std::string value;
        switch (row) {
        case Launcher::kNetGame:
            label = "GAME";
            value = D_EntryTitle(e) + (e.version.empty() ? "" : " (" + e.version + ")");
            break;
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
        const std::string shown = fit(look, row == Launcher::kNetGame ? value : "< " + value + " >",
                                      V_UiWidth() - 12 - 28 - textWidth(look, label) - 12);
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
        note = net_.botSkill < 0 ? "SET IN OPTIONS: BOTS" : "EVERY BOT PLAYS AT THIS SKILL";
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
    // (HOST's GAME: Cross opens its lists.)
    const bool onGame = netRow_ < static_cast<int>(rows.size()) &&
                        rows[static_cast<std::size_t>(netRow_)] == Launcher::kNetGame;
    // (Left and right change the rows: their < > say so; START hosts,
    // or joins the empty server as its host.)
    Launcher::drawFooter(look, {note,
                                setUp && !setUpWarning_.empty() ? Tone::Warn : Tone::Grey,
                                {{V_ConfirmButton(), onGame ? "CHOOSE" : ""},

                                 {V_BackButton(), "BACK"},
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

auto Multiplayer::colPingEnd() -> int
{
    return colPlayersEnd() - 64;
}

auto Multiplayer::colType() -> int
{
    return colPingEnd() - 44 - 72;
}

auto Multiplayer::colAddress() -> int
{
    return colType() - 132;
}

auto Multiplayer::typeName(NetSource source) -> const char*
{
    switch (source) {
    case NetSource::AdHoc:
        return "AD-HOC";
    case NetSource::Network:
        return "NETWORK";
    case NetSource::Saved:
        return "SAVED";
    case NetSource::Internet:
        return "INTERNET";
    }
    return "";
}

auto Multiplayer::drawColumns(const Look& look, int y) -> void
{
    drawText(look, Launcher::kColName, y, "NAME", look.gold);
    drawText(look, colAddress(), y, "ADDRESS", look.gold);
    drawText(look, colType(), y, "TYPE", look.gold);
    drawText(look, colPingEnd() - textWidth(look, "PING"), y, "PING", look.gold);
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
    // in the games found; Square: INTERNET's FILTER. Empty until △
    // SEARCH: the games found fill it.)
    const std::vector<Hint> hints =
        onlineHints(false, false, tab == Launcher::kTabInternet ? "FILTER" : "");
    std::string note;
    drawPanel(look, Launcher::listTop());
    drawColumns(look, Launcher::listTop());
    // A search starting: its steps above the buttons (CHECKING YOUR
    // GAMES, CHECKING AD-HOC, CONNECTING TO <NETWORK>), or what went
    // wrong.
    if (!app_.status_.empty())
        note = app_.status_;
    else if (!joinNote_.empty())
        note = joinNote_;
    if (filtering_) {
        drawFilter(look);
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
    if (!pickingGame_) // (the list's up and down its own)
        netRow_ = std::clamp(netRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const NetRow row = rows[static_cast<std::size_t>(netRow_)];
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    const bool joining = !net_.host && setUpServer_.empty();
    if (hostTabShown() && pickingGame_) {
        handleHostPicks(in);
        return nullptr;
    }
    if (hostTabShown()) {
        // ONLINE's HOST: L and R the tab, Square its OPTIONS (as the
        // other tabs).
        const int shoulder = in.down(platform::PadButton::RShoulder)   ? 1
                             : in.down(platform::PadButton::LShoulder) ? -1
                                                                       : 0;
        if (shoulder != 0) {
            setJoinTab((joinTab() + shoulder + Launcher::kJoinTabCount) % Launcher::kJoinTabCount);
            app_.sound("DSPSTOP");
            return nullptr;
        }
        if (netRow_ < static_cast<int>(rows.size()) &&
            rows[static_cast<std::size_t>(netRow_)] == Launcher::kNetGame && in.down(in.confirm)) {
            const std::vector<Launcher::Pick> picks = hostPicks();
            const auto on = std::find_if(picks.begin(), picks.end(),
                                         [](const Launcher::Pick& p) { return p.on; });
            gamePick_ = on == picks.end() ? 0 : static_cast<int>(on - picks.begin());
            pickTab_ = kPickGame;
            mapPick_ = modPick_ = 0;
            pickingGame_ = true;
            app_.sound("DSPISTOL");
            return nullptr;
        }
    }
    if (joining && filtering_) {
        handleFilter(in); // (INTERNET's, before a search too)
    } else if (joining) {
        // ONLINE: L and R the tab; Triangle searches; Square, INTERNET's
        // FILTER; Cross and START wait for a game found.
        const int shoulder = in.down(platform::PadButton::RShoulder)   ? 1
                             : in.down(platform::PadButton::LShoulder) ? -1
                                                                       : 0;
        if (shoulder != 0) {
            setJoinTab((joinTab() + shoulder + Launcher::kJoinTabCount) % Launcher::kJoinTabCount);
            app_.sound("DSPSTOP");
        } else if (joinTab() == Launcher::kTabInternet && in.down(platform::PadButton::West)) {
            filtering_ = true;
            filterRow_ = 0;
            app_.sound("DSPISTOL");
        } else if (in.down(in.cancel)) { // (Triangle: SEARCH here, not back)
            I_WifiCancel();              // (no network game after all)
            wifiChangedAt_ = 0;
            app_.screen_ = Launcher::Screen::List;
        } else if (in.down(platform::PadButton::North)) {
            startBrowse(in.cancel); // (or why not, below)
        }
    } else if (turn) {
        changeNet(row, turn);
    }
    if (!joining && in.back && !setUpServer_.empty()) {
        setUpServer_.clear();
        app_.screen_ = Launcher::Screen::Found;
    } else if (!joining && in.back) {
        // (ONLINE's HOST: back to the list; BOTS: to the game's DETAILS)
        I_WifiCancel(); // (no network game after all)
        wifiChangedAt_ = 0;
        if (net_.offline)
            app_.openDetails();
        else
            app_.screen_ = Launcher::Screen::List;
    } else if (!joining && in.down(platform::PadButton::Start)) {
        // Host or join: the game starts with the network's
        // arguments (sys/i_net), its lobby first.
        const CatalogEntry& chosen = gameEntry();
        if (!setUpServer_.empty())
            I_BrowseStop(true); // (Wi-Fi stays up for the game)
        app_.netArgs_ = netArguments(chosen);
        // (When the game ends: BOTS, back to the game's DETAILS;
        // hosted or a server set up, to ONLINE.)
        M_EditSettings().online_return = net_.offline ? 3 : 2;
        M_SaveDefaults();
        app_.showStarting(chosen);
        return &chosen;
    }
    return nullptr;
}

} // namespace engine::network
