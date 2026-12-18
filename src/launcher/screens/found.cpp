// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: GAMES FOUND: the games asked for (nearby, a server, the internet),
// matched to the games here, filtered.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::startBrowse(platform::PadButton cancel) -> void
{
    joinNote_.clear();
    status_ = "CHECKING YOUR GAMES...";
    showFrame();
    I_Printf("launcher: checking your games\n");
    // (The WADs' parts were cached as the launcher started: no file is
    // read here.)
    for (const Row& row : allRows_)
        for (const CatalogEntry* e : row.versions)
            if (!e->needs)
                fingerprintOf(*e);
    variantFor(0); // (and the games' with mods)

    // What SERVER says to ask (a server from the list moves up: the last
    // used first); nothing to ask: why, on ONLINE.
    std::string address;
    if (joinTab() == kTabList) {
        const Server* server = chosenServer();
        if (!server) {
            joinNote_ = "NO SERVERS: " + button(PadGlyph::Square) + " ADDS ONE";
            status_.clear();
            return;
        }
        putFirst(*server);
        address = servers_.front().address;
    }
    I_Printf("launcher: your games checked\n");
    M_SaveDefaults(); // (SERVER and the address, for next time)
    status_ = net_.wifi ? "CONNECTING TO THE NETWORK..." : "CHECKING AD-HOC...";
    showFrame();                  // (shown at once: the network's modules take a while to load)
    std::uint32_t previous = ~0u; // (the button that started it is still down)
    const auto stop =
        static_cast<std::uint32_t>(cancel) | static_cast<std::uint32_t>(platform::PadButton::Start);
    auto progress = [&]() {
        if (platform::system().quitRequested())
            platform::system().exit();
        // (WI-FI AUTO: the network it connects to, without the dialog.)
        if (net_.wifi && !I_WifiTrying().empty())
            status_ = "CONNECTING TO " + upperCase(I_WifiTrying()) + "...";
        showFrame();
        const std::uint32_t buttons = platform::input().poll().buttons;
        const std::uint32_t pressed = buttons & ~previous;
        previous = buttons;
        return (pressed & stop) == 0;
    };
    std::string why;
    internet_ = joinTab() == kTabInternet;
    const bool up = I_BrowseStart(!net_.wifi, address, internet_, progress, why);
    status_.clear();
    if (!up) {
        joinNote_ = why;
        return;
    }
    found_.clear();
    foundRow_ = 0;
    details_ = false;
    detailsKey_.clear(); // (LIST's INFO: none opened yet)
    searching_ = true;
    searchSince_ = nowMs();
    screen_ = Screen::Found;
}

auto Launcher::logFound() -> void
{
    std::string list;
    for (const NetFound& g : allFound_)
        list += keyOf(g) + (shown(g) ? ";" : "-;");
    if (list == loggedFound_)
        return;
    loggedFound_ = list;
    // (All heard, the filter's hidden ones too.)
    for (const NetFound& g : allFound_) {
        const CatalogEntry* mine = entryForFound(g);
        I_Printf("launcher: found %s%s at %s (%s, %d of %d): %s%s\n", g.info.title.c_str(),
                 g.info.saved ? (", continuing \"" + g.info.savedName + "\"").c_str() : "",
                 g.address.empty() ? "ad hoc" : g.address.c_str(),
                 g.chocolate ? g.version.c_str() : "PSP DOOM", g.joined, g.players,
                 mine ? mine->title.c_str() : "not installed here",
                 shown(g) ? "" : " (hidden by the filter)");
    }
}

auto Launcher::keyOf(const NetFound& g) -> std::string
{
    return g.address + "|" + std::to_string(g.info.fingerprint) + "|" + g.info.title;
}

auto Launcher::detailsGame() const -> const NetFound*
{
    for (const NetFound& g : found_)
        if (keyOf(g) == detailsKey_)
            return &g;
    return nullptr;
}

auto Launcher::fingerprintOf(const CatalogEntry& e) -> std::uint32_t
{
    const auto known = fingerprints_.find(e.key);
    if (known != fingerprints_.end())
        return known->second;
    const std::uint32_t f = D_EntryFingerprint(e);
    fingerprints_.emplace(e.key, f);
    return f;
}

auto Launcher::entryForFound(const NetFound& found) -> const CatalogEntry*
{
    if (!found.chocolate)
        return entryFor(found.info.fingerprint);
    if (!found.protocolKnown)
        return nullptr; // (a Chocolate Doom before 3.0: another protocol)
    // An empty one plays no game yet: the first to join (its
    // controller) brings theirs, and sets the game up (SET UP THE GAME).
    if (emptyServer(found))
        return entry().needs ? nullptr : &entry();
    const CatalogEntry* best = nullptr;
    auto rank = [](const CatalogEntry& e) {
        const int release = e.version == "2024" ? 2 : e.version == "BFG EDITION" ? 1 : 0;
        return (e.freedoom ? 10 : 0) + release;
    };
    // (Each game as it is without mods: Chocolate Doom has none.)
    for (const Row& row : allRows_)
        for (const CatalogEntry* listed : row.versions) {
            const CatalogEntry* e = &plainOf(listed->key);
            if (!e->needs && !e->named && e->files.empty() && e->dehFiles.empty() &&
                e->mode == found.gamemode && e->mission == found.gamemission &&
                (!best || rank(*e) < rank(*best)))
                best = e;
        }
    return best;
}

auto Launcher::portOf(const NetFound& found) -> std::string
{
    std::string port;
    std::string word;
    for (const char c : found.version + " ") {
        if (c != ' ') {
            word += c;
            continue;
        }
        if (!word.empty() && std::isdigit(static_cast<unsigned char>(word[0])))
            break;
        if (!word.empty())
            port += (port.empty() ? "" : " ") + word;
        word.clear();
    }
    return upperCase(port);
}

auto Launcher::playsOriginalRules(const NetFound& found) -> bool
{
    if (!found.chocolate)
        return true;
    const std::string port = portOf(found);
    return port == "CHOCOLATE DOOM" || port == "CRISPY DOOM" || port == "PSP DOOM";
}

auto Launcher::foundPlayers() -> int
{
    return std::clamp(M_Settings().found_players, 0, 2);
}

auto Launcher::foundGames() -> int
{
    return std::clamp(M_Settings().found_games, 0, 4);
}

auto Launcher::foundPing() -> int
{
    return std::clamp(M_Settings().found_ping, 0, static_cast<int>(std::size(kPingLimits)) - 1);
}

auto Launcher::pingName(int n) -> std::string
{
    return n == 0 ? "ANY PING" : "UNDER " + std::to_string(kPingLimits[n]) + "MS";
}

auto Launcher::gamesOf(const NetFound& g) -> int
{
    if (g.chocolate && !g.protocolKnown)
        return 4; // (before Chocolate Doom 3.0: another protocol)
    if (!entryForFound(g))
        return 3; // (its IWAD or mods not here)
    return playsOriginalRules(g) ? 1 : 2;
}

auto Launcher::shown(const NetFound& g) -> bool
{
    if (!internet_)
        return true;
    if (foundPing() > 0 && g.ping > kPingLimits[foundPing()])
        return false;
    if ((foundPlayers() == 1 && g.joined > 0) || (foundPlayers() == 2 && g.joined == 0))
        return false;
    return foundGames() == 0 || gamesOf(g) == foundGames();
}

auto Launcher::emptyServer(const NetFound& found) -> bool
{
    return found.chocolate && found.joined == 0 && found.protocolKnown;
}

auto Launcher::openServerSetup(const NetFound& found) -> void
{
    setUpServer_ = found.address;
    setUpWarning_ = playsOriginalRules(found)
                        ? std::string()
                        : "MAY GO OUT OF SYNC: " + portOf(found) + " PLAYS ITS OWN RULES";
    screen_ = Screen::Multiplayer;
    netRow_ = 0;
    const CatalogEntry& e = entry();
    net_.episode = e.mode == commercial ? 1 : e.firstEpisode;
    net_.map = e.firstMap;
    net_.save = -1;
}

auto Launcher::entryFor(std::uint32_t fingerprint) -> const CatalogEntry*
{
    const CatalogEntry& chosen = entry();
    if (!chosen.needs && fingerprintOf(chosen) == fingerprint)
        return &chosen;
    for (const Row& row : allRows_)
        for (const CatalogEntry* e : row.versions)
            if (!e->needs && fingerprintOf(*e) == fingerprint)
                return e;
    // The host's game with other mods than those on here: played with
    // the host's (yours unchanged).
    return variantFor(fingerprint);
}

auto Launcher::foundMap(const NetGameInfo& info) -> std::string
{
    char map[16];
    if (info.episode == 0)
        std::snprintf(map, sizeof(map), "MAP%02d", info.map);
    else
        std::snprintf(map, sizeof(map), "E%dM%d", info.episode, info.map);
    return map;
}

auto Launcher::drawFound(const Look& look, const std::string& ok, const std::string& backKey)
    -> void
{
    if (details_) {
        drawDetails(look, backKey);
        return;
    }
    // Under ONLINE's tabs (L and R go on to another); the internet's
    // filter above its games.
    const std::string heading = "ONLINE";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    drawTabBar(look, joinTabTitles(), joinTab());
    const bool filtered = internet_ && !allFound_.empty();
    // (The list in its panel, under the internet's filter line.)
    const int listTop = filtered ? kListTop + kRowHeight + 6 : kListTop;
    const int listRows = panelRows(listTop);
    drawPanel(look, listTop);
    if (filtered) {
        // The filter, and how many it shows.
        std::string filters = button(PadGlyph::Square) + " FILTER: " +
                              (foundGames() == 0 ? "ALL GAMES" : kGamesNames[foundGames()]);
        if (foundPlayers() != 0)
            filters += std::string(", ") + kPlayersNames[foundPlayers()];
        if (foundPing() != 0)
            filters += ", " + pingName(foundPing());
        filters +=
            " (" + std::to_string(found_.size()) + " OF " + std::to_string(allFound_.size()) + ")";
        drawText(look, (SCREENWIDTH - textWidth(look, filters)) / 2, kListTop, filters, look.grey);
    }
    // The header, the games below it; above the buttons, the search:
    // SEARCHING FOR GAMES..., then nothing (the games are there) or NO
    // GAMES FOUND.
    drawColumns(look, listTop, true);
    const std::string searchState = searching_          ? std::string("SEARCHING FOR GAMES...")
                                    : allFound_.empty() ? std::string("NO GAMES FOUND")
                                                        : std::string();
    const int gamesTop = listTop + kOnlineRow;
    const int gameRows = listRows - 1;
    if (found_.empty() && !allFound_.empty()) {
        drawText(look, 24, gamesTop, "NONE SHOWN", look.gold);
        drawText(look, 24, gamesTop + kOnlineRow,
                 fit(look, std::to_string(allFound_.size()) + " SERVERS HIDDEN BY THE FILTER",
                     panelRight() - 28),
                 look.grey);
        if (filtering_)
            drawFilter(look);
        else
            drawFooter(look, {searchState, Tone::Grey, onlineHints(false, false, "FILTER")});
        return;
    }
    if (found_.empty()) {
        drawFooter(look,
                   {searchState, searching_ ? Tone::Grey : Tone::Gold, onlineHints(false, false)});
        return;
    }
    const int count = static_cast<int>(found_.size());
    const int top = std::clamp(foundRow_ - gameRows + 2, 0, std::max(0, count - gameRows));
    for (int r = 0; r < gameRows && top + r < count; ++r) {
        const int i = top + r;
        const NetFound& g = found_[static_cast<std::size_t>(i)];
        const CatalogEntry* mine = entryForFound(g);
        const bool selected = i == foundRow_;
        const int y = gamesTop + r * kOnlineRow;
        if (selected)
            drawText(look, 14, y, ">", look.white);
        // NAME, ADDRESS, PING, PLAYERS.
        const std::uint8_t* plain = selected ? look.white : look.grey;
        const std::string players = std::to_string(g.joined) + "/" + std::to_string(g.players);
        drawText(look, colPlayersEnd() - textWidth(look, players), y, players, plain);
        const std::string ping = g.ping > 0 ? std::to_string(g.ping) + "MS" : "-";
        drawText(look, kColPingEnd - textWidth(look, ping), y, ping, plain);
        const std::string address = g.address.empty() ? "AD-HOC" : shortAddress(g.address);
        drawText(look, kColAddress, y,
                 fit(look, address, kColPingEnd - textWidth(look, ping) - 6 - kColAddress), plain);
        const int rightX = kColAddress;
        // (A Chocolate Doom server by its name; ours by the game, and
        // SAVE: first when it continues a saved game.)
        const std::string title =
            g.chocolate ? g.info.title // (empty: PLAYERS 0/n, START PLAY)
                        : std::string(g.info.saved ? "SAVE: " : "") +
                              (mine ? D_EntryTitle(*mine) +
                                          (mine->version.empty() ? "" : " (" + mine->version + ")")
                                    : g.info.title);
        // Gold: one to join; red: joinable, but maybe not in sync; grey:
        // cannot be joined.
        drawText(look, kColName, y, fit(look, title, rightX - 6 - kColName),
                 !mine                    ? look.grey
                 : selected               ? look.white
                 : !playsOriginalRules(g) ? nullptr
                                          : look.gold);
    }
    // (The chosen game: its row's colour says if it can be joined; ✕
    // DETAILS, the rest.)
    const NetFound& g = found_[static_cast<std::size_t>(foundRow_)];
    const CatalogEntry* mine = entryForFound(g);
    if (filtering_) {
        drawFilter(look);
        return;
    }
    const bool canStart = mine != nullptr || emptyServer(g);
    drawFooter(look, {searchState, Tone::Grey, onlineHints(true, canStart)});
}

auto Launcher::drawFilter(const Look& look) -> void
{
    drawFilterPanel(look,
                    {{"PLAYERS", kPlayersNames[foundPlayers()]},
                     {"GAMES", kGamesNames[foundGames()]},
                     {"MOST LAG", pingName(foundPing())}},
                    filterRow_,
                    std::to_string(found_.size()) + " OF " + std::to_string(allFound_.size()) +
                        " SHOWN");
}

auto Launcher::drawFilterPanel(const Look& look, const std::vector<FilterRow>& rows, int at,
                               const std::string& what) -> void
{
    const int kLeft = (SCREENWIDTH - 240) / 2, kRight = kLeft + 240;
    constexpr int kTop = 56;
    const int kBottom = kTop + 54 + static_cast<int>(rows.size()) * kRowHeight;
    const std::uint8_t* dark = &look.colormap[28 * 256];
    for (int y = kTop; y < kBottom; ++y)
        for (int x = kLeft; x < kRight; ++x) {
            std::uint8_t& p = screens[0][y * SCREENWIDTH + x];
            p = y == kTop || y == kBottom - 1 || x == kLeft || x == kRight - 1 ? look.whiteIndex
                                                                               : dark[p];
        }
    const std::string title = "FILTER";
    drawText(look, (SCREENWIDTH - textWidth(look, title)) / 2, kTop + 6, title, look.gold);
    int y = kTop + 22;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i, y += kRowHeight) {
        const FilterRow& row = rows[static_cast<std::size_t>(i)];
        const bool selected = i == at;
        if (selected)
            drawText(look, kLeft + 6, y, ">", look.white);
        drawText(look, kLeft + 16, y, row.first, selected ? look.white : nullptr);
        const std::string value = "< " + row.second + " >";
        drawText(look, kRight - 10 - textWidth(look, value), y, value,
                 selected ? look.white : look.grey);
    }
    drawText(look, (SCREENWIDTH - textWidth(look, what)) / 2, kBottom - 14, what, look.grey);
    drawFooter(look, {"",
                      Tone::Grey,
                      {{PadGlyph::UpDown, "CHOOSE"},
                       {PadGlyph::LeftRight, "CHANGE"},
                       {PadGlyph::Cross, "DONE"}}});
}

auto Launcher::refilter() -> void
{
    const std::string chosen = foundRow_ < static_cast<int>(found_.size())
                                   ? found_[static_cast<std::size_t>(foundRow_)].address
                                   : std::string();
    found_.clear();
    for (const NetFound& g : allFound_)
        if (shown(g)) {
            if (!chosen.empty() && g.address == chosen)
                foundRow_ = static_cast<int>(found_.size());
            found_.push_back(g);
        }
    foundRow_ = std::clamp(foundRow_, 0, std::max(0, static_cast<int>(found_.size()) - 1));
}

// Screen::Found's buttons.
auto Launcher::handleFound(const Input& in) -> const CatalogEntry*
{
    // GAMES FOUND: kept up to date while shown (asked again
    // every five seconds: games come and go); SEARCHING FOR
    // GAMES for kSearchMs, then NO GAMES FOUND if none came.
    // Triangle searches again. One installed here joined.
    I_BrowsePoll();
    allFound_ = I_BrowseGames();
    refilter();
    logFound();
    if (searching_ && (!allFound_.empty() || nowMs() - searchSince_ > kSearchMs))
        searching_ = false;
    // (LIST's INFO: the server's game, its DETAILS once it answers.)
    if (infoFromList_ && !details_ && !found_.empty() && detailsKey_.empty()) {
        details_ = true;
        savedNote_.clear();
        detailsKey_ = keyOf(found_.front());
    }
    // Back from LIST's INFO: to LIST.
    auto backToList = [this]() {
        I_BrowseStop(net_.wifi); // (Wi-Fi stays up: ONLINE again)
        infoFromList_ = false;
        details_ = false;
        detailsKey_.clear();
        savedNote_.clear();
        screen_ = Screen::Multiplayer;
        sound("DSPSTOP");
    };
    // Cross: a game's DETAILS; Start joins it (from either).
    const NetFound* toJoin = nullptr;
    if (details_) {
        if (in.down(in.cancel) && infoFromList_) {
            backToList();
        } else if (in.down(in.cancel)) {
            details_ = false;
            savedNote_.clear();
        } else if (in.down(platform::PadButton::Start)) {
            // (an empty server: SET UP THE GAME, the rest joined)
            const NetFound* game = detailsGame();
            if (game && emptyServer(*game)) {
                details_ = false;
                openServerSetup(*game);
            } else {
                toJoin = game;
            }
        } else if (in.down(platform::PadButton::West)) {
            // SAVE SERVER: its host, by the host's name.
            if (const NetFound* game = detailsGame(); game && !game->address.empty()) {
                const Server* kept = chosenServer();
                const std::string keptAddress = kept ? kept->address : "";
                Server server;
                server.address = game->address;
                server.name =
                    D_CleanName(game->info.host.empty() ? game->info.title : game->info.host);
                servers_.load();
                // (one saved already keeps the name you gave it)
                const auto known =
                    std::find_if(servers_.begin(), servers_.end(),
                                 [&](const Server& s) { return s.address == server.address; });
                if (known != servers_.end()) {
                    savedNote_ = "ALREADY SAVED AS " + known->name;
                } else {
                    putFirst(server);
                    // (ONLINE keeps the server it was on)
                    net_.address = 0;
                    for (std::size_t i = 0; i < servers_.size(); ++i)
                        if (servers_[i].address == keptAddress)
                            net_.address = static_cast<int>(i);
                    savedNote_ = "SAVED IN SERVERS AS " + server.name;
                    sound("DSPISTOL");
                }
            }
        }
    } else if (filtering_) {
        // FILTER (the internet's list): up and down choose, left
        // and right change; the list behind follows.
        filterRow_ = std::clamp(filterRow_ + in.upDown, 0, 2);
        const int change = in.down(platform::PadButton::Right)  ? 1
                           : in.down(platform::PadButton::Left) ? -1
                                                                : 0;
        if (change != 0) {
            auto wrap = [change](int value, int count) {
                return ((value + change) % count + count) % count;
            };
            if (filterRow_ == 0)
                M_EditSettings().found_players = wrap(foundPlayers(), 3);
            else if (filterRow_ == 1)
                M_EditSettings().found_games = wrap(foundGames(), 5);
            else
                M_EditSettings().found_ping =
                    wrap(foundPing(), static_cast<int>(std::size(kPingLimits)));
            refilter();
            sound("DSPSTOP");
        }
        if (in.down(in.confirm) || in.down(in.cancel) || in.down(platform::PadButton::West)) {
            filtering_ = false;
            sound("DSPISTOL");
        }
    } else {
        foundRow_ =
            std::clamp(foundRow_ + in.upDown, 0, std::max(0, static_cast<int>(found_.size()) - 1));
        const int shoulder = in.down(platform::PadButton::RShoulder)   ? 1
                             : in.down(platform::PadButton::LShoulder) ? -1
                                                                       : 0;
        if (in.down(in.cancel) && infoFromList_) {
            backToList();
        } else if (in.down(in.cancel)) {
            // Back to the game list (the search was the tab's).
            I_BrowseStop(net_.wifi);
            I_WifiCancel(); // (no network game after all: Wi-Fi down)
            wifiChangedAt_ = 0;
            screen_ = Screen::List;
        } else if (shoulder != 0) {
            // On to another tab.
            I_BrowseStop(net_.wifi); // (Wi-Fi stays up: ONLINE again)
            infoFromList_ = false;
            screen_ = Screen::Multiplayer;
            setJoinTab((joinTab() + shoulder + kJoinTabCount) % kJoinTabCount);
            sound("DSPSTOP");
        } else if (internet_ && in.down(platform::PadButton::West)) {
            filtering_ = true;
            filterRow_ = 0;
            sound("DSPISTOL");
        } else if (in.down(platform::PadButton::North)) {
            I_BrowseAgain();
            allFound_.clear();
            found_.clear();
            foundRow_ = 0;
            searching_ = true;
            searchSince_ = nowMs();
        } else if (in.down(in.confirm) && !found_.empty()) {
            details_ = true;
            savedNote_.clear();
            detailsKey_ = keyOf(found_[static_cast<std::size_t>(foundRow_)]);
        } else if (in.down(platform::PadButton::Start) && !found_.empty()) {
            // (an empty server: SET UP THE GAME, the rest joined)
            const NetFound& game = found_[static_cast<std::size_t>(foundRow_)];
            if (emptyServer(game))
                openServerSetup(game);
            else
                toJoin = &game;
        }
    }
    if (toJoin && !entryForFound(*toJoin))
        I_Printf("launcher: %s not installed here: cannot join it\n", toJoin->info.title.c_str());
    if (toJoin) {
        if (const CatalogEntry* chosen = entryForFound(*toJoin)) {
            I_BrowseStop(true); // (Wi-Fi stays up for the game)
            if (net_.wifi)
                netArgs_ = {"-connect", toJoin->address};
            else
                netArgs_ = {"-local", "-join"}; // (the first of that game nearby)
            // (Back to ONLINE when the game ends, searching again.)
            M_EditSettings().online_return = 1;
            M_SaveDefaults();
            showStarting(*chosen);
            return chosen;
        }
    }
    return nullptr;
}

} // namespace engine::launcher
