// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: GAMES FOUND: the games asked for (nearby, a server, the internet),
// matched to the games here, filtered.
//
#include "launcher/network/multiplayer.h"

namespace engine::network {

using namespace launcher;

auto Multiplayer::startBrowse(platform::PadButton cancel) -> void
{
    joinNote_.clear();
    app_.status_ = "CHECKING YOUR GAMES...";
    app_.showFrame();
    I_Printf("launcher: checking your games\n");
    // (The WADs' parts were cached as the launcher started: no file is
    // read here.)
    for (const Row& row : app_.allRows_)
        for (const CatalogEntry* e : row.versions)
            if (!e->needs)
                fingerprintOf(*e);
    app_.variantFor(0); // (and the games' with mods)

    // What SERVER says to ask (a server from the list moves up: the last
    // used first); nothing to ask: why, on ONLINE.
    std::string address;
    if (joinTab() == Launcher::kTabList) {
        const Server* server = chosenServer();
        if (!server) {
            joinNote_ = "NO SERVERS: " + button(PadGlyph::Square) + " ADDS ONE";
            app_.status_.clear();
            return;
        }
        app_.putFirst(*server);
        address = app_.servers_.front().address;
    }
    I_Printf("launcher: your games checked\n");
    M_SaveDefaults(); // (SERVER and the address, for next time)
    app_.status_ = net_.wifi ? "CONNECTING TO THE NETWORK..." : "CHECKING AD-HOC...";
    app_.showFrame();             // (shown at once: the network's modules take a while to load)
    std::uint32_t previous = ~0u; // (the button that started it is still down)
    const auto stop =
        static_cast<std::uint32_t>(cancel) | static_cast<std::uint32_t>(platform::PadButton::Start);
    auto progress = [&]() {
        if (platform::system().quitRequested())
            platform::system().exit();
        // (WI-FI AUTO: the network it connects to, without the dialog.)
        if (net_.wifi && !I_WifiTrying().empty())
            app_.status_ = "CONNECTING TO " + Launcher::upperCase(I_WifiTrying()) + "...";
        app_.showFrame();
        const std::uint32_t buttons = platform::input().poll().buttons;
        const std::uint32_t pressed = buttons & ~previous;
        previous = buttons;
        return (pressed & stop) == 0;
    };
    std::string why;
    internet_ = joinTab() == Launcher::kTabInternet;
    const bool up = I_BrowseStart(!net_.wifi, address, internet_, progress, why);
    app_.status_.clear();
    if (!up) {
        joinNote_ = why;
        return;
    }
    found_.clear();
    foundRow_ = 0;
    details_ = false;
    detailsKey_.clear(); // (LIST's INFO: none opened yet)
    searching_ = true;
    searchSince_ = Launcher::nowMs();
    app_.screen_ = Launcher::Screen::Found;
}

auto Multiplayer::logFound() -> void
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

auto Multiplayer::keyOf(const NetFound& g) -> std::string
{
    return g.address + "|" + std::to_string(g.info.fingerprint) + "|" + g.info.title;
}

auto Multiplayer::detailsGame() const -> const NetFound*
{
    for (const NetFound& g : found_)
        if (keyOf(g) == detailsKey_)
            return &g;
    return nullptr;
}

auto Multiplayer::fingerprintOf(const CatalogEntry& e) -> std::uint32_t
{
    const auto known = app_.fingerprints_.find(e.key);
    if (known != app_.fingerprints_.end())
        return known->second;
    const std::uint32_t f = D_EntryFingerprint(e);
    app_.fingerprints_.emplace(e.key, f);
    return f;
}

auto Multiplayer::entryForFound(const NetFound& found) -> const CatalogEntry*
{
    if (!found.chocolate)
        return entryFor(found.info.fingerprint);
    if (!found.protocolKnown)
        return nullptr; // (a Chocolate Doom before 3.0: another protocol)
    // An empty one plays no game yet: the first to join (its
    // controller) brings theirs, and sets the game up (SET UP THE GAME).
    if (emptyServer(found))
        return app_.entry().needs ? nullptr : &app_.entry();
    const CatalogEntry* best = nullptr;
    auto rank = [](const CatalogEntry& e) { return (e.freedoom ? 10 : 0) + e.edition; };
    // (Each game as it is without mods: Chocolate Doom has none.)
    for (const Row& row : app_.allRows_)
        for (const CatalogEntry* listed : row.versions) {
            const CatalogEntry* e = &app_.plainOf(listed->key);
            if (!e->needs && !e->named && e->files.empty() && e->dehFiles.empty() &&
                e->mode == found.gamemode && e->mission == found.gamemission &&
                (!best || rank(*e) < rank(*best)))
                best = e;
        }
    return best;
}

auto Multiplayer::portOf(const NetFound& found) -> std::string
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
    return Launcher::upperCase(port);
}

auto Multiplayer::playsOriginalRules(const NetFound& found) -> bool
{
    if (!found.chocolate)
        return true;
    const std::string port = portOf(found);
    return port == "CHOCOLATE DOOM" || port == "CRISPY DOOM" || port == "PSP DOOM";
}

auto Multiplayer::foundPlayers() -> int
{
    return std::clamp(M_Settings().found_players, 0, 2);
}

auto Multiplayer::foundGames() -> int
{
    return std::clamp(M_Settings().found_games, 0, 4);
}

auto Multiplayer::foundPing() -> int
{
    return std::clamp(M_Settings().found_ping, 0,
                      static_cast<int>(std::size(Launcher::kPingLimits)) - 1);
}

auto Multiplayer::pingName(int n) -> std::string
{
    return n == 0 ? "ANY PING" : "UNDER " + std::to_string(Launcher::kPingLimits[n]) + "MS";
}

auto Multiplayer::gamesOf(const NetFound& g) -> int
{
    if (g.chocolate && !g.protocolKnown)
        return 4; // (before Chocolate Doom 3.0: another protocol)
    if (!entryForFound(g))
        return 3; // (its IWAD or mods not here)
    return playsOriginalRules(g) ? 1 : 2;
}

auto Multiplayer::shown(const NetFound& g) -> bool
{
    if (!internet_)
        return true;
    if (foundPing() > 0 && g.ping > Launcher::kPingLimits[foundPing()])
        return false;
    if ((foundPlayers() == 1 && g.joined > 0) || (foundPlayers() == 2 && g.joined == 0))
        return false;
    return foundGames() == 0 || gamesOf(g) == foundGames();
}

auto Multiplayer::emptyServer(const NetFound& found) -> bool
{
    return found.chocolate && found.joined == 0 && found.protocolKnown;
}

auto Multiplayer::openServerSetup(const NetFound& found) -> void
{
    setUpServer_ = found.address;
    setUpWarning_ = playsOriginalRules(found)
                        ? std::string()
                        : "MAY GO OUT OF SYNC: " + portOf(found) + " PLAYS ITS OWN RULES";
    app_.screen_ = Launcher::Screen::Multiplayer;
    netRow_ = 0;
    const CatalogEntry& e = app_.entry();
    net_.episode = e.mode == commercial ? 1 : e.firstEpisode;
    net_.map = e.firstMap;
    net_.save = -1;
}

auto Multiplayer::entryFor(std::uint32_t fingerprint) -> const CatalogEntry*
{
    const CatalogEntry& chosen = app_.entry();
    if (!chosen.needs && fingerprintOf(chosen) == fingerprint)
        return &chosen;
    for (const Row& row : app_.allRows_)
        for (const CatalogEntry* e : row.versions)
            if (!e->needs && fingerprintOf(*e) == fingerprint)
                return e;
    // The host's game with other mods than those on here: played with
    // the host's (yours unchanged).
    return app_.variantFor(fingerprint);
}

auto Multiplayer::foundMap(const NetGameInfo& info) -> std::string
{
    char map[16];
    if (info.episode == 0)
        std::snprintf(map, sizeof(map), "MAP%02d", info.map);
    else
        std::snprintf(map, sizeof(map), "E%dM%d", info.episode, info.map);
    return map;
}

auto Multiplayer::drawFound(const Look& look, const std::string& ok, const std::string& backKey)
    -> void
{
    if (details_) {
        drawDetails(look, backKey);
        return;
    }
    // Under ONLINE's tabs (L and R go on to another); the internet's
    // filter above its games.
    Launcher::drawTabBar(look, joinTabTitles(), joinTab());
    const bool filtered = internet_ && !allFound_.empty();
    // (The list in its panel, under the internet's filter line.)
    const int panelTop = filtered ? Launcher::listTop() + kRowHeight + 6 : Launcher::listTop();
    const int listRows = panelRows(panelTop);
    drawPanel(look, panelTop);
    if (filtered) {
        // The filter, and how many it shows.
        std::string filters =
            button(PadGlyph::Square) +
            " FILTER: " + (foundGames() == 0 ? "ALL GAMES" : Launcher::kGamesNames[foundGames()]);
        if (foundPlayers() != 0)
            filters += std::string(", ") + Launcher::kPlayersNames[foundPlayers()];
        if (foundPing() != 0)
            filters += ", " + pingName(foundPing());
        filters +=
            " (" + std::to_string(found_.size()) + " OF " + std::to_string(allFound_.size()) + ")";
        drawText(look, (V_UiWidth() - textWidth(look, filters)) / 2, Launcher::listTop(), filters,
                 look.grey);
    }
    // The header, the games below it; above the buttons, the search:
    // SEARCHING FOR GAMES..., then nothing (the games are there) or NO
    // GAMES FOUND.
    drawColumns(look, panelTop, true);
    const std::string searchState = searching_          ? std::string("SEARCHING FOR GAMES...")
                                    : allFound_.empty() ? std::string("NO GAMES FOUND")
                                                        : std::string();
    const int gamesTop = panelTop + Launcher::kOnlineRow;
    const int gameRows = listRows - 1;
    if (found_.empty() && !allFound_.empty()) {
        drawText(look, 24, gamesTop, "NONE SHOWN", look.gold);
        drawText(look, 24, gamesTop + Launcher::kOnlineRow,
                 fit(look, std::to_string(allFound_.size()) + " SERVERS HIDDEN BY THE FILTER",
                     panelRight() - 28),
                 look.grey);
        if (filtering_)
            drawFilter(look);
        else
            Launcher::drawFooter(look,
                                 {searchState, Tone::Grey, onlineHints(false, false, "FILTER")});
        return;
    }
    if (found_.empty()) {
        Launcher::drawFooter(
            look, {searchState, searching_ ? Tone::Grey : Tone::Gold, onlineHints(false, false)});
        return;
    }
    const int count = static_cast<int>(found_.size());
    const int top = std::clamp(foundRow_ - gameRows + 2, 0, std::max(0, count - gameRows));
    for (int r = 0; r < gameRows && top + r < count; ++r) {
        const int i = top + r;
        const NetFound& g = found_[static_cast<std::size_t>(i)];
        const CatalogEntry* mine = entryForFound(g);
        const bool selected = i == foundRow_;
        const int y = gamesTop + r * Launcher::kOnlineRow;
        if (selected)
            drawText(look, 14, y, ">", look.white);
        // NAME, ADDRESS, PING, PLAYERS.
        const std::uint8_t* plain = selected ? look.white : look.grey;
        const std::string players = std::to_string(g.joined) + "/" + std::to_string(g.players);
        drawText(look, colPlayersEnd() - textWidth(look, players), y, players, plain);
        const std::string ping = g.ping > 0 ? std::to_string(g.ping) + "MS" : "-";
        drawText(look, Launcher::kColPingEnd - textWidth(look, ping), y, ping, plain);
        const std::string address = g.address.empty() ? "AD-HOC" : shortAddress(g.address);
        drawText(look, Launcher::kColAddress, y,
                 fit(look, address,
                     Launcher::kColPingEnd - textWidth(look, ping) - 6 - Launcher::kColAddress),
                 plain);
        const int rightX = Launcher::kColAddress;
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
        drawText(look, Launcher::kColName, y, fit(look, title, rightX - 6 - Launcher::kColName),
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
    Launcher::drawFooter(look, {searchState, Tone::Grey, onlineHints(true, canStart)});
}

auto Multiplayer::drawFilter(const Look& look) -> void
{
    Launcher::drawFilterPanel(look,
                              {{"PLAYERS", Launcher::kPlayersNames[foundPlayers()]},
                               {"GAMES", Launcher::kGamesNames[foundGames()]},
                               {"MOST LAG", pingName(foundPing())}},
                              filterRow_,
                              std::to_string(found_.size()) + " OF " +
                                  std::to_string(allFound_.size()) + " SHOWN");
}

auto Multiplayer::refilter() -> void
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
auto Multiplayer::handleFound(const Input& in) -> const CatalogEntry*
{
    // GAMES FOUND: kept up to date while shown (asked again
    // every five seconds: games come and go); SEARCHING FOR
    // GAMES for kSearchMs, then NO GAMES FOUND if none came.
    // Triangle searches again. One installed here joined.
    I_BrowsePoll();
    allFound_ = I_BrowseGames();
    refilter();
    logFound();
    if (searching_ && (!allFound_.empty() || Launcher::nowMs() - searchSince_ > kSearchMs))
        searching_ = false;
    // (LIST's INFO: the server's game, its DETAILS once it answers.)
    if (infoFromList_ && !details_ && !found_.empty() && detailsKey_.empty()) {
        details_ = true;
        app_.savedNote_.clear();
        detailsKey_ = keyOf(found_.front());
    }
    // Back from LIST's INFO: to LIST.
    auto backToList = [this]() {
        I_BrowseStop(net_.wifi); // (Wi-Fi stays up: ONLINE again)
        infoFromList_ = false;
        details_ = false;
        detailsKey_.clear();
        app_.savedNote_.clear();
        app_.screen_ = Launcher::Screen::Multiplayer;
        app_.sound("DSPSTOP");
    };
    // Cross: a game's DETAILS; Start joins it (from either).
    const NetFound* toJoin = nullptr;
    if (details_) {
        if (in.down(in.cancel) && infoFromList_) {
            backToList();
        } else if (in.down(in.cancel)) {
            details_ = false;
            app_.savedNote_.clear();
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
                app_.servers_.load();
                // (one saved already keeps the name you gave it)
                const auto known =
                    std::find_if(app_.servers_.begin(), app_.servers_.end(),
                                 [&](const Server& s) { return s.address == server.address; });
                if (known != app_.servers_.end()) {
                    app_.savedNote_ = "ALREADY SAVED AS " + known->name;
                } else {
                    app_.putFirst(server);
                    // (ONLINE keeps the server it was on)
                    net_.address = 0;
                    for (std::size_t i = 0; i < app_.servers_.size(); ++i)
                        if (app_.servers_[i].address == keptAddress)
                            net_.address = static_cast<int>(i);
                    app_.savedNote_ = "SAVED IN SERVERS AS " + server.name;
                    app_.sound("DSPISTOL");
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
                    wrap(foundPing(), static_cast<int>(std::size(Launcher::kPingLimits)));
            refilter();
            app_.sound("DSPSTOP");
        }
        if (in.down(in.confirm) || in.down(in.cancel) || in.down(platform::PadButton::West)) {
            filtering_ = false;
            app_.sound("DSPISTOL");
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
            app_.screen_ = Launcher::Screen::List;
        } else if (shoulder != 0) {
            // On to another tab.
            I_BrowseStop(net_.wifi); // (Wi-Fi stays up: ONLINE again)
            infoFromList_ = false;
            app_.screen_ = Launcher::Screen::Multiplayer;
            setJoinTab((joinTab() + shoulder + Launcher::kJoinTabCount) % Launcher::kJoinTabCount);
            app_.sound("DSPSTOP");
        } else if (internet_ && in.down(platform::PadButton::West)) {
            filtering_ = true;
            filterRow_ = 0;
            app_.sound("DSPISTOL");
        } else if (in.down(platform::PadButton::North)) {
            I_BrowseAgain();
            allFound_.clear();
            found_.clear();
            foundRow_ = 0;
            searching_ = true;
            searchSince_ = Launcher::nowMs();
        } else if (in.down(in.confirm) && !found_.empty()) {
            details_ = true;
            app_.savedNote_.clear();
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
                app_.netArgs_ = {"-connect", toJoin->address};
            else
                app_.netArgs_ = {"-local", "-join"}; // (the first of that game nearby)
            // (Back to ONLINE when the game ends, searching again.)
            M_EditSettings().online_return = 1;
            M_SaveDefaults();
            app_.showStarting(*chosen);
            return chosen;
        }
    }
    return nullptr;
}

auto Multiplayer::drawDetails(const Look& look, const std::string& backKey) -> void
{
    const NetFound* g = detailsGame();
    if (!g) {
        drawText(look, 28, Launcher::listTop(), "THIS GAME IS NO LONGER WAITING", look.gold);
        drawText(look, 28, Launcher::listTop() + kRowHeight, "(IT STARTED, OR ITS HOST LEFT)",
                 look.grey);
        Launcher::drawFooter(look, {"", Tone::Grey, {{V_BackButton(), "BACK"}}});
        return;
    }
    const CatalogEntry* mine = entryForFound(*g);
    const std::string title = fit(look, g->info.title, V_UiWidth() - 24);
    drawText(look, (V_UiWidth() - textWidth(look, title)) / 2, Launcher::tabsTop(), title,
             look.white);
    // A Chocolate Doom server says only which game: its host sets the
    // rest as the game starts.
    const std::string setByHost = "SET BY ITS HOST";
    const std::string where = g->address.empty() ? "NEARBY (AD-HOC)" : g->address;
    const std::pair<const char*, std::string> rows[] = {
        {"YOUR GAME",
         mine ? D_EntryTitle(*mine) + (mine->version.empty() ? "" : " (" + mine->version + ")")
              : "NOT INSTALLED"},
        {"MODE", g->chocolate ? setByHost : Launcher::kModeNames[std::clamp(g->info.mode, 0, 2)]},
        {"SKILL",
         g->chocolate ? setByHost : Launcher::kSkillNames[std::clamp(g->info.skill, 0, 4)]},
        {"START MAP", g->chocolate ? setByHost : foundMap(g->info)},
        {"SAVED GAME", g->chocolate ? setByHost
                       : g->info.saved
                           ? "CONTINUES \"" + Launcher::upperCase(g->info.savedName) + "\""
                           : "NEW GAME"},
        {"PLAYERS", std::to_string(g->joined) + " OF UP TO " + std::to_string(g->players)},
        {"HOST", g->chocolate
                     ? Launcher::upperCase(g->version) + ", " + where
                     : (g->info.host.empty() ? std::string() : g->info.host + ", ") + where},
        {"PING", g->ping > 0 ? std::to_string(g->ping) + " MS" : "-"},
    };
    int y = Launcher::listTop();
    for (const auto& [label, value] : rows) {
        drawText(look, 28, y, label, nullptr);
        const int x = 28 + 80;
        drawText(look, x, y, fit(look, value, V_UiWidth() - 12 - x),
                 !mine && std::string(label) == "YOUR GAME" ? nullptr : look.white);
        y += kRowHeight;
    }
    const bool risky = mine && !playsOriginalRules(*g);
    const std::string note = !app_.savedNote_.empty() ? app_.savedNote_
                             : g->chocolate && !g->protocolKnown
                                 ? "TOO OLD: NEEDS CHOCOLATE DOOM 3.0"
                             : risky ? "MAY GO OUT OF SYNC: " + portOf(*g) + " PLAYS ITS OWN RULES"
                             : mine  ? "YOU HAVE THIS GAME"
                                     : "NOT INSTALLED HERE: CANNOT BE JOINED";
    const bool canStart = mine != nullptr || emptyServer(*g);
    Launcher::drawFooter(look,
                         {note,
                          (mine && !risky) || !app_.savedNote_.empty() ? Tone::Grey : Tone::Warn,
                          {{PadGlyph::Square, g->address.empty() ? "" : "SAVE SERVER"},
                           {V_BackButton(), "BACK"},
                           {PadGlyph::Start, "PLAY", {}, !canStart}}});
}

} // namespace engine::network
