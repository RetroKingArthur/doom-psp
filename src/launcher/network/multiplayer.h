// SPDX-License-Identifier: GPL-2.0-or-later
//
// MULTIPLAYER (src/launcher/network): a launcher of its own, beside the
// games' one (src/launcher/games), the launcher coordinating both, with what else is the network's (the saved servers, Wi-Fi,
// the player's name and quick chat, still the games' launcher's screens):
// entered from the game list's ONLINE (joining: AD-HOC, INTERNET; GAMES
// FOUND and a found game's DETAILS) and from a game's
// HOST and BOTS (a game set up and hosted). Its screens and what they keep
// are its own; what it shares with the games' launcher (the look and its
// font, the sounds, the keyboard, the frame, the saved servers, the bots,
// the games scanned) it asks that one for (app_). Its parts are moved in
// here bit by bit.
//
#pragma once

#include "launcher/launcher_class.h"

namespace engine::network {

class Multiplayer
{
public:
    explicit Multiplayer(launcher::Launcher& app) : app_(app) {}

private:
    friend class launcher::Launcher;
    using Launcher = launcher::Launcher;
    using Input = Launcher::Input;
    using NetRow = Launcher::NetRow;
    using Look = launcher::Look;
    using Tone = V_Tone;
    using Hint = V_Hint;
    using SavedSlot = Launcher::SavedSlot;
    using Screen = Launcher::Screen;

    launcher::Launcher& app_;

    // The rows shown: hosting sets the game up, joining takes the host's.
    std::vector<NetRow> netRows() const;
    static std::vector<std::string> joinTabTitles();
    static int joinTab();
    // Another tab: AD-HOC or Wi-Fi as it needs (Wi-Fi begun once it rests,
    // kWifiSettleMs after).
    void setJoinTab(int tab);
    // ONLINE's HOST shown (not BOTS, offline; not SET UP THE GAME).
    bool hostTabShown() const { return net_.host && !net_.offline && setUpServer_.empty(); }
    // Hosting begun: the last place left for a person, the first row.
    void hostReady();
    // The game set up: HOST's own (host_game; the first that plays if it
    // is not here), else (BOTS, SET UP THE GAME) the one chosen in the list.
    const CatalogEntry& gameEntry() const;
    // HOST's GAME list: every game and edition here that plays.
    std::vector<Launcher::Pick> hostPicks() const;
    void setHostGame(const CatalogEntry& e);
    // HOST's lists (GAME, MAPS, MODS): drawn, their buttons.
    void drawHostPicks(const Look& look);
    void handleHostPicks(const Input& in);
    // ONLINE's SEARCH: every entry's fingerprint known first (a host
    // announces its game by it), then the network up and asking; GAMES
    // FOUND if it is, else why not, on ONLINE.
    void startBrowse(platform::PadButton cancel);
    // The games found, in the log as the list changes: each with the game
    // of yours it plays (a start that does not join says why).
    void logFound();
    // A found game, told apart from the others (DETAILS follows it while
    // the list changes).
    static std::string keyOf(const NetFound& g);
    // The game DETAILS shows, if it is still waiting.
    const NetFound* detailsGame() const;
    std::uint32_t fingerprintOf(const CatalogEntry& e);
    // The entry installed here that plays the game a host announced (the
    // one chosen in the list, if it does), or null.
    // The game of yours a found one plays: ours by its fingerprint; a
    // Chocolate Doom server's (no fingerprint, only which game) by the game
    // alone, no mods: id's IWAD before Freedoom's, its original release
    // before the BFG Edition's and the 2024 re-release's (Chocolate Doom
    // players play v1.9; another release is warned of in the waiting room).
    const CatalogEntry* entryForFound(const NetFound& found);
    // The program a found server runs, from its version ("CHOCOLATE DOOM",
    // "WOOF").
    static std::string portOf(const NetFound& found);
    // Whether a found server's program plays the original games' rules, as
    // ours do with Chocolate Doom (else, Boom's and MBF's descendants, Woof
    // and the like, may play their own: the game would go out of sync).
    static bool playsOriginalRules(const NetFound& found);
    static int foundPlayers();
    static int foundGames();
    static int foundPing();
    static int foundType();
    static std::string pingName(int n);
    // Which of GAMES a found server is (1 PLAYABLE ... 4 LEGACY).
    int gamesOf(const NetFound& g);
    // Whether GAMES FOUND shows a server (the internet's: as filtered).
    bool shown(const NetFound& g);
    // A Chocolate Doom dedicated server nobody is on yet.
    static bool emptyServer(const NetFound& found);
    // GAMES FOUND -> SET UP THE GAME for an empty dedicated server: this
    // player will be its controller, so it chooses as HOST A GAME does.
    void openServerSetup(const NetFound& found);
    const CatalogEntry* entryFor(std::uint32_t fingerprint);
    // ONLINE (on its tab last used: HOST, AD-HOC, INTERNET), or the chosen
    // game's BOTS (offline: bots in the other places).
    void openMultiplayer(bool host, bool offline = false);
    // A game's INFO: its BOTS tab (offline, the game chosen in the list):
    // set up as it opens, its rows drawn under INFO's title, its buttons
    // (START plays; INFO's own: back, L and R).
    void openBots();
    void drawBots(const Look& look);
    const CatalogEntry* handleBots(const Input& in);
    void changeNet(NetRow row, int turn);
    std::string netMapName(const CatalogEntry& e) const;
    // The game's arguments for the network game set up (sys/i_net).
    std::vector<std::string> netArguments(const CatalogEntry& e) const;
    // HOST A GAME or SET UP THE GAME: the chosen game, the settings.
    void drawMultiplayer(const Look& look, const std::string& ok, const std::string& backKey);
    // (Wi-Fi AUTO: the remembered network, connecting meanwhile; only if it
    // failed, `troubleOnly`: ONLINE's tabs say nothing they need not.)
    void drawWifiStatus(const Look& look, bool troubleOnly = false) const;
    static int panelRows(int top);
    static int panelRight();
    static void drawPanel(const Look& look, int top);
    static int colPlayersEnd();
    static int colPingEnd();
    static int colType();
    static int colAddress();
    // A found game's TYPE: AD-HOC, NETWORK, SAVED, INTERNET.
    static const char* typeName(NetSource source);
    static std::string shortAddress(const std::string& address);
    // A games list's header.
    static void drawColumns(const Look& look, int y);
    // ONLINE's bottom line, the same on every tab and in the games found:
    // ✕ INFO (greyed out with no game chosen), □ the screen's own
    // (OPTIONS, FILTER; "" none), △ SEARCH, ○ BACK, START PLAY (greyed out with
    // nothing that can be joined chosen).
    static std::vector<V_Hint> onlineHints(bool chosen, bool canPlay,
                                           const std::string& square = "");
    // ONLINE (joining or, Square, hosting): a tab for each way to find
    // games (L and R); below, what the buttons do there.
    void drawJoin(const Look& look, const std::string& ok, const std::string& backKey);
    static std::string foundMap(const NetGameInfo& info);
    // DETAILS: one found game, all there is to know; Start joins it.
    void drawDetails(const Look& look, const std::string& backKey);
    void drawFound(const Look& look, const std::string& ok, const std::string& backKey);
    // FILTER: a panel over the internet's list.
    void drawFilter(const Look& look);
    void handleFilter(const Input& in);
    // found_: those of allFound_ the filter shows. (The row chosen stays on
    // its game as others come and go, or the filter changes.)
    void refilter();
    launcher::NetSetup net_;
    bool botsTab_ = false; // (BOTS drawn in INFO's tab, under its title)
    // HOST's GAME lists open (Cross on GAME): its tab (GAMES, MAPS, MODS),
    // each tab's row.
    enum PickTab : int
    {
        kPickGame,
        kPickMaps,
        kPickMods,
        kPickTabs
    };
    bool pickingGame_ = false;
    int pickTab_ = kPickGame;
    int gamePick_ = 0, mapPick_ = 0, modPick_ = 0;
    int netRow_ = 0;
    std::vector<NetFound> found_;
    std::string loggedFound_; // (logFound's last)
    // CONNECTION last changed (0: settled); kWifiSettleMs after, WI-FI is
    // brought up.
    std::uint32_t wifiChangedAt_ = 0;
    static constexpr std::uint32_t kWifiSettleMs = 1000;
    // GAMES FOUND lists the internet's public servers.
    bool internet_ = false;
    // SET UP THE GAME: the empty dedicated server it is for ("" not).
    std::string setUpServer_;
    std::string setUpWarning_; // (its program plays its own rules) // GAMES FOUND
    int foundRow_ = 0;
    std::vector<NetFound> allFound_; // (found_: those the filter shows)
    bool filtering_ = false;         // FILTER open
    int filterRow_ = 0;
    // GAMES FOUND: how long a search lasts with nothing found.
    static constexpr std::uint64_t kSearchMs = 6000;
    bool searching_ = false; // (else: SEARCH FINISHED)
    std::uint64_t searchSince_ = 0;
    bool details_ = false;   // a game's DETAILS shown
    std::string detailsKey_; // (keyOf)
    std::string joinNote_;   // why the last SEARCH could not start
    // Each screen's buttons, once a frame (run): the entry chosen (the
    // launcher ends, playing it), else null.
    const CatalogEntry* handleMultiplayer(const Input& in);
    const CatalogEntry* handleFound(const Input& in);
};

} // namespace engine::network
