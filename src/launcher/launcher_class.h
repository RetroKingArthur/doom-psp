// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's screens and what they keep (Launcher, run by D_RunLauncher):
// the class shared by the launcher's files, each defining its part.
//
#pragma once

#include "launcher/model/arguments.h"
#include "launcher/model/bots.h"
#include "launcher/model/mods.h"
#include "launcher/model/my_games.h"
#include "launcher/model/servers.h"
#include "launcher/model/wad_scan.h"
#include "launcher/model/text.h"
#include "launcher/launcher.h"
#include "ui/m_bindings.h"
#include "launcher/choice.h"
#include "launcher/look.h"
#include "launcher/rows.h"
#include "launcher/getmods/archive.h"
#include "launcher/getmods/tasks.h"
#include "launcher/update/updater.h"
#include "launcher/upload/server.h"
#include "launcher/wad_reader.h"
#include "core/doomdef.h"
#include "core/m_argv.h"
#include "game/d_autotest.h"
#include "game/d_cache.h"
#include "game/d_icon.h"
#include "game/d_mods.h"
#include "game/d_player.h"
#include "game/d_records.h"
#include "game/d_demos.h"
#include "game/g_game.h"
#include "game/m_quickchat.h"
#include "game/m_misc.h"
#include "ui/m_control_rows.h"
#include "ui/m_graphics_rows.h"
#include "ui/m_layout_rows.h"
#include "game/m_settings.h"
#include "ui/m_sound_rows.h"
#include "launcher/install/installation.h"
#include "platform/Platform.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_footer.h"
#include "ui/v_rows.h"
#include "render/v_tabs.h"
#include "render/v_video.h"
#include "sys/i_net.h"
#include "sys/i_sound.h"
#include "sys/i_system.h"
#include "sys/i_video.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <strings.h>

namespace engine::launcher {

class Launcher
{
    // (Declared first: the members below take and return them.)
    enum class Screen
    {
        List,
        Options,
        Bindings,
        Settings,
        Multiplayer,
        Found,       // GAMES FOUND (joining)
        GameDetails, // the chosen entry's GAME DETAILS
        Player,      // OPTIONS: MULTIPLAYER (your name and icon)
        Servers,     // OPTIONS: MULTIPLAYER: SERVERS
        QuickChat,   // OPTIONS: MULTIPLAYER: QUICK CHAT
        Wifi,        // OPTIONS: MULTIPLAYER: WI-FI (the saved connections)
        Customize,   // OPTIONS: CUSTOMIZATION (the bots made)
        BotEdit,     // OPTIONS: CUSTOMIZATION: a bot made or changed
        Help,        // OPTIONS: HELP (its topics, or one of them)
        GetMods,     // OPTIONS: GET MODS (from the idgames archive)
        Cache,       // OPTIONS: CACHE (its size, its limit, every game's)
        Gallery,     // OPTIONS: GALLERY (the screenshots)
        MyGames,     // OPTIONS: MY GAMES (the player's own: a game, its pack and mods)
        MyGameEdit,  // OPTIONS: MY GAMES: one made or changed
        MyGamePick,  // OPTIONS: MY GAMES: a list its row is chosen from
        Update,      // OPTIONS: UPDATE (a newer version: looked for, said)
    };

public:
    explicit Launcher(const Catalog& catalog);

    const CatalogEntry& run();

private:
    // Where a screen's tabs and what it shows begin (render/v_tabs: from the
    // UI's room).
    static int tabsTop() { return V_TopTabRowY(); }
    static int listTop() { return V_TopTabBodyY(); }
    // The rows a list shows, down to the bottom lines (the UI's room).
    static int visibleRows() { return (footerTop() - listTop()) / kRowHeight; }
    // A page with a title under its tabs (a game's details, a mod's page):
    // what it shows from under the title, and the rows of a list there.
    static int titledTop() { return listTop() + kRowHeight + 4; }
    static int titledRows() { return (footerTop() - titledTop()) / kRowHeight; }
    // The game list's: no heading, its tabs at the top, more rows.
    static int gamesTop() { return V_TopTabBodyY(); }
    static int gameRows() { return (footerTop() - gamesTop()) / kRowHeight; }

    Tab& tab();
    const Row& currentRow();
    // A row's chosen version (shared by the tabs).
    int versionOf(const Row& row);
    const CatalogEntry& entryOf(const Row& row);
    const CatalogEntry& entry();

    // The previous / next version of the chosen game, around the ends.
    void switchVersion(int direction);

    // ALL's rows: the game marked CURRENTLY PLAYING first, under its own
    // heading, then every group. Sets playingRow_ (-1: none shown).
    void showPlaying();

    // The game marked CURRENTLY PLAYING (its version), if any.

    bool isPlaying(const Row& row) const;

    // Square: marks the chosen game (its version) CURRENTLY PLAYING, or
    // clears the mark; kept in playing.txt.
    void togglePlaying();

    // ONLINE (Circle on the list): joining a game, or (Square there) HOST A
    // GAME of the chosen entry.
    enum NetRow
    {
        kNetConnection,
        kNetSearch, // joining: AD-HOC, NETWORK, INTERNET search
        kNetList,   // LIST: a saved server (a row each)
        kNetPlayers,
        kNetMode,
        kNetSkill,
        kNetMap,
        kNetBot2, // a bot (or none) in places 2, 3 and 4
        kNetBot3,
        kNetBot4,
        kNetBotSkill,
        kNetPublic, // hosting over Wi-Fi: LIST ON THE INTERNET (the master server)
        kNetStart,  // hosting over a network: a new game, or a saved one continued
    };
    // The rows shown: hosting sets the game up, joining takes the host's.
    std::vector<NetRow> netRows() const;

    // ONLINE's tabs (L and R): where it looks for games.
    enum JoinTab
    {
        kTabAdHoc,    // PSPs nearby, without a network
        kTabNetwork,  // this Wi-Fi network (broadcast)
        kTabList,     // a saved server
        kTabInternet, // Chocolate Doom's master server's public servers
        kJoinTabCount
    };
    static constexpr const char* kJoinTabNames[kJoinTabCount] = {"AD-HOC", "NETWORK", "LIST",
                                                                 "INTERNET"};
    static std::vector<std::string> joinTabTitles();
    static int joinTab();
    // Another tab: AD-HOC or Wi-Fi as it needs (Wi-Fi begun once it rests,
    // kWifiSettleMs after), the row its first (LIST: the server last used).
    void setJoinTab(int tab);
    // LIST's ADD A SERVER: NAME and ADDRESS typed (the keyboard), or SAVE:
    // first in the list, chosen.
    void addServer();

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

    static std::uint64_t nowMs();

    void showFrame();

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

    // GAMES FOUND on the internet: its FILTER (Square). PLAYERS; GAMES, by
    // what joining them would be (as the rows' colours: PLAYABLE gold,
    // OTHER RULES red, MISSING MODS and LEGACY grey); MOST LAG.
    static constexpr const char* kPlayersNames[] = {"ALL", "EMPTY", "WITH PLAYERS"};
    static constexpr const char* kGamesNames[] = {"ALL", "PLAYABLE", "OTHER RULES", "MISSING MODS",
                                                  "LEGACY"};
    static constexpr int kPingLimits[] = {0, 50, 100, 150, 250};
    static int foundPlayers();
    static int foundGames();
    static int foundPing();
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

    // --- The launcher's music and sounds (SETTINGS) ------------------------

    // The WADs you have with songs: every game's and mod's files, each once.
    const std::vector<MusicWad>& musicWads();

    // The WADs you have with a font (STCFN...), under the data directory.
    const std::vector<std::string>& fontWads();

    // Every game's and mod's files, each once: those with songs, those with
    // a font (once: their directories are read).
    void scanWads();

    // (What the scan learnt: wads_, a WadScan, model/wad_scan.)

    // FONT: "" AUTO (the first game's: ALL lists id's games first), "*"
    // each game's own, else a WAD's (one removed since: AUTO's).
    static constexpr const char* kEachGamesFont = "*";

    bool fontMissing();

    // AUTO's: an official Doom game's (id's, not Freedoom), else the
    // fallback look's game.
    std::string autoFont() const;

    void applyFont();
    // The WAD whose font is shown ("": each game's own).
    std::string fontWadShown();

    std::string fontName();

    // YOUR NAME: as typed (D_CleanName), else the system's nickname.
    std::string nameShown();

    // The on-screen keyboard; empty: the system's nickname again.
    void typeName();

    // YOUR ICON: NONE (the colour's head), then each PNG in icons/ (under
    // the data directory), by name.
    std::vector<std::string> iconFiles();

    // The icon before or after `icon`: NONE, then each in icons/.
    std::string nextIcon(const std::string& icon, int turn);

    void changeIcon(int turn);

    // An icon's name as shown (YOUR ICON's, or a bot's).
    std::string iconName(const Look& look, const std::string& chosen);

    // An icon (YOUR ICON, a bot's) as the game will show it, in this look's
    // palette; null if none chosen, or the file is gone or no picture.
    // Made once a file.
    const std::vector<std::uint8_t>* iconPreview(const Look& look, const std::string& chosen);

    // FONT: AUTO, EACH GAME'S OWN, then each WAD with a font.
    void changeFont(int turn);

    // The setting's WAD among them; -1 if none chosen, or it is not there
    // (removed since).
    int musicIndex();

    // What the scan knows of a WAD (under the data directory): nothing if
    // it is not there.
    ScannedWad scannedOf(const std::string& path);

    std::string musicName();

    std::string songName();

    // A GENMIDI bank for a WAD without one: the first game's that has one.
    const std::vector<std::uint8_t>& anyGenmidi();

    // The setting's song, looping; nothing (silence) when none is chosen
    // or its WAD or song is not there.
    void playMusic();

    static void setText(const char*& setting, const std::string& value);

    // MUSIC FROM: NONE, then each WAD with songs (each set of songs once); a
    // WAD chosen starts on its title song (else its first level's).
    void changeMusic(int turn);

    // SONG: the chosen WAD's songs, around.
    void changeSong(int turn);

    // One of Doom's menu sounds (DSPSTOP...), from the game whose look the
    // launcher falls back on; none if SOUNDS is off or it has none.
    void sound(const char* name);
    // Read ahead, so that the first time is not late.
    void loadSounds(std::initializer_list<const char*> names);

    // How deep a screen is: going deeper sounds as a menu opening, back up
    // as one closing.
    static int depth(Screen screen);

    // The chosen game about to start: remembered, the list shown as it loads.
    void showStarting(const CatalogEntry& chosen);

    // The chosen game's GAME DETAILS (its START rows kept while it stays
    // the one chosen).
    void openDetails();

    // ONLINE (joining), or HOST A GAME of the chosen game (from its
    // DETAILS: ad-hoc or over Wi-Fi as ONLINE's tab last used), or its BOTS
    // (offline: no network, bots in the other places).
    void openMultiplayer(bool host, bool offline = false);

    // --- SERVERS: saved servers, by name -------------------------------------

    // (The saved servers: servers_, a ServerList, model/servers.)

    // (The bots made: bots_, a BotList, model/bots.)

    // The bot edited kept (a name no other bot has), back to the list.
    void saveBot();

    // Bot `index` gone: HOST A GAME's places keep the others.
    void deleteBot(int index);

    // LIST's server (net_.address: its index), on that tab, if there is one.
    const Server* chosenServer() const;

    // A server first (new, or moved up: the last used first), chosen.
    void putFirst(Server server); // (a copy: it may be one of servers_)

    // A server's name and address, on the keyboard; false if left.
    bool editServer(Server& server);

    // The maps a game can start on: MAP01 to MAP32, or E1M1 to the last
    // episode's ninth (the first with the shareware; the fourth with
    // Ultimate Doom; further for an add-on starting beyond, as SIGIL's
    // fifth).
    int lastEpisode(const CatalogEntry& e) const;

    void changeNet(NetRow row, int turn);

    // The saves of the entry HOST A GAME is for (its slots, read once: the
    // PSP's system reads each a moment).
    struct SavedSlot
    {
        bool used = false;
        SaveSummary summary;
    };
    void scanSaves(const CatalogEntry& e);

    std::string savedGameName(const CatalogEntry& e, int slot) const;

    std::string netMapName(const CatalogEntry& e) const;

    // Bot n's (1 the first made): its skill, BOT SKILL's for all, else its
    // own (0 EASY .. 4 NIGHTMARE); its name; its icon.
    const BotProfile& botOf(int bot) const;
    int botSkill(int bot) const;
    std::string botName(int bot) const;
    static constexpr const char* kBotSkills[] = {"EASY", "NORMAL", "HARD", "VERY HARD",
                                                 "NIGHTMARE"};

    // -bot's arguments for bot n in place `slot` (0-3).
    std::vector<std::string> botArguments(int slot, int bot) const;

    // The game's arguments for the network game set up (sys/i_net).
    std::vector<std::string> netArguments(const CatalogEntry& e) const;

public:
    const std::vector<std::string>& netArgs() const;

private:
    // To the previous / next game in the tab (past the headings).
    void step(int direction);

    // To the previous / next tab, around the ends.
    void switchTab(int direction);

    // The tabs: as many as fit around the current one, between the L and R
    // buttons that switch them.
    void drawTabs(const Look& look);
    // SETTINGS: the tab shown's rows, and one changed.
    // The picture behind a screen: the shown game's, or the widest of its
    // versions' (the 2024 release's widescreen one for its classic version
    // too) when the look is the game's own.
    const std::vector<std::uint8_t>& widestArt(const Look& look);
    std::vector<SettingRow> settingsRows();
    void changeSetting(int index, int turn);
    // SETTINGS: LAUNCHER's rows, in the order shown (kLauncherRows). (Its
    // own SMOOTHING: the game's is GRAPHICS'. Its screen is always the
    // display's own.)
    enum class LauncherRow
    {
        Smoothing, // its pixels as its frame is scaled up
        Music,     // ON or OFF
        MusicFrom, // a WAD with songs
        Song,      // that WAD's songs
        Sounds,    // Doom's menu sounds
        Font,      // the launcher's letters
        AutoCheck, // a new version looked for once a day
    };
    static constexpr LauncherRow kLauncherRows[] = {
        LauncherRow::Smoothing, LauncherRow::Music, LauncherRow::MusicFrom, LauncherRow::Song,
        LauncherRow::Sounds,    LauncherRow::Font,  LauncherRow::AutoCheck,
    };
    SettingRow launcherRow(LauncherRow row);
    void changeLauncherRow(LauncherRow row, int turn);
    // SETTINGS: DEBUG's rows, in the order shown (kDebugRows).
    enum class DebugRow
    {
        Options, // more figures with SHOW FPS, and HW TEST
        Logging, // doom.log
    };
    static constexpr DebugRow kDebugRows[] = {DebugRow::Options, DebugRow::Logging};
    SettingRow debugRow(DebugRow row);
    void changeDebugRow(DebugRow row);

    // How the parts every screen shares (render/v_tabs, v_footer) are
    // written: the launcher's font, on this look.
    static V_Font fontOn(const Look& look);
    // `titles`' tab bar, `current` underlined (ONLINE's too).
    static void drawTabBar(const Look& look, const std::vector<std::string>& titles, int current,
                           int y = V_TopTabRowY());

    // HOST A GAME or SET UP THE GAME: the chosen game, the settings.
    void drawMultiplayer(const Look& look, const std::string& ok, const std::string& backKey);

    // (Wi-Fi AUTO: the remembered network, connecting meanwhile; only if it
    // failed, `troubleOnly`: ONLINE's tabs say nothing they need not.)
    void drawWifiStatus(const Look& look, bool troubleOnly = false) const;

    // ONLINE's lists (its tabs' and the games found): rows kOnlineRow apart,
    // a line between each (no frame), drawn even with nothing in them; room
    // kept under them for the Wi-Fi line.
    static constexpr int kOnlineRow = 12;
    static constexpr int kPanelLeft = 10;
    static int panelRows(int top);
    static int panelRight();
    static void drawPanel(const Look& look, int top);

    // The games lists' columns: NAME, ADDRESS (the port only if not 2342),
    // PING and PLAYERS, from these x (PING and PLAYERS end there).
    static constexpr int kColName = 24, kColAddress = 120, kColPingEnd = 238;
    static int colPlayersEnd();
    static std::string shortAddress(const std::string& address);
    // A games list's header, or LIST's (servers: NAME, ADDRESS).
    static void drawColumns(const Look& look, int y, bool games);

    // ONLINE's bottom line, the same on every tab and in the games found:
    // ✕ INFO (greyed out with no game chosen), □ the tab's own (ADD,
    // FILTER; "" none), △ SEARCH, ○ BACK, START PLAY (greyed out with
    // nothing that can be joined chosen).
    static std::vector<V_Hint> onlineHints(bool chosen, bool canPlay,
                                           const std::string& square = "");

    // ONLINE (joining or, Square, hosting): a tab for each way to find
    // games (L and R); below, what the buttons do there.
    void drawJoin(const Look& look, const std::string& ok, const std::string& backKey);

    // LIST's ADD A SERVER: a panel over the list.
    void drawAddServer(const Look& look);

    // GAMES FOUND: the games waiting for players, those installed here
    // joinable.
    static std::string upperCase(std::string text);

    static constexpr const char* kModeNames[] = {"CO-OP", "DEATHMATCH", "ALTDEATH"};
    static constexpr const char* kSkillNames[] = {"I'M TOO YOUNG TO DIE", "HEY, NOT TOO ROUGH",
                                                  "HURT ME PLENTY", "ULTRA-VIOLENCE", "NIGHTMARE!"};

    // The bottom of a screen (render/v_footer), in the launcher's font.
    using Hint = V_Hint;
    using Tone = V_Tone;
    using Footer = V_Footer;
    static void drawFooter(const Look& look, const Footer& f);

    // A small pencil (YOUR NAME is typed, not chosen), its tip at the left,
    // in this look's colours; returns its width.
    static int drawPencil(const Look& look, int x, int y);

    // OPTIONS: CUSTOMIZATION: BOTS, the bots made (each one's skill at the
    // right, the chosen one's icon above).
    void drawCustomize(const Look& look);

    // A bot made or changed: NAME, ICON (its picture above), SKILL, SAVE.
    void drawBotEdit(const Look& look);

    // OPTIONS: MULTIPLAYER: YOUR NAME (typed: a pencil, no arrows), YOUR
    // ICON (its preview at the right); the ID under the name.
    void drawPlayer(const Look& look, const std::string& ok, const std::string& backKey,
                    const std::string& change);

    // A quick chat message on the keyboard (at most kQuickChatLength, as
    // the game's font has it); false if left, or empty.
    bool editMessage(std::string& message);

    // The pad button that sends `key` in play (its glyph), "" if none.
    static std::string padButtonFor(int key);

    // HELP: its topics; or one, explained, Cross going to where it is set.
    void drawHelp(const Look& look);

    // QUICK CHAT: the list (CO-OP or DEATHMATCH, L/R), its count of the
    // most; adding, editing, deleting (Square again).
    void drawQuickChat(const Look& look, const std::string& ok, const std::string& backKey);

    // SERVERS: name at the left, address at the right; the hints for
    // adding, editing and deleting (a deletion asks for Square again).
    // OPTIONS: MULTIPLAYER: WI-FI: the PSP's saved connections (its Network
    // Settings), by number; 0: ASK EVERY TIME (last).
    std::vector<int> wifiRows() const;

    void openWifi();

    void drawWifi(const Look& look, const std::string& ok, const std::string& backKey);

    void drawServers(const Look& look, const std::string& ok, const std::string& backKey);

    // GAME DETAILS: what the chosen entry is made of, and whether it plays.
    void drawGameDetails(const Look& look, const std::string& backKey);

    // GAME DETAILS' PROGRESS: each skill's levels finished, and those of
    // the one chosen (finished white, the others grey). Only a game played
    // fairly counts them (g_game: from NEW GAME, no level chosen, no cheat).
    void drawLevelsFinished(const Look& look, const CatalogEntry& e);
    // --- GAME DETAILS' MAPS and MODS: packs and mods on a game (screens/mods) -
    // The game (by key), as listed and without mods: what mods go on.
    const CatalogEntry& plainOf(const std::string& key) const;
    // Its entry in the list, to change (its mods).
    CatalogEntry* editable(const std::string& key);
    const CatalogMod* findMod(const std::string& key) const;
    const CatalogMaps* findMaps(const std::string& key) const;
    // The game made again with the pack and mods mods.txt has for it.
    void applyChoices(const std::string& key);
    // A pack's or mod's key, from when they were games of their own
    // (launch.txt, playing.txt): the game it ran on, chosen there (unless a
    // choice was made for that game since); any other key as it is.
    std::string movedKey(const std::string& key);
    // MAPS' rows: none (the game's own levels: null), then each level pack
    // made for its kind of game.
    std::vector<const CatalogMaps*> mapRows(const CatalogEntry& game) const;
    void drawMaps(const Look& look, const CatalogEntry& e);
    // The game's PROGRESS, cache and START rows again (another pack or mod:
    // another game, as far as what it keeps goes).
    void refreshDetails();
    // MODS' rows: every gameplay mod, those that fit the game first.
    std::vector<const CatalogMod*> modRows(const CatalogEntry& game) const;
    // Why a mod cannot go on the game ("" it can).
    static std::string whyNot(const CatalogMod& mod, const CatalogEntry& game);
    void drawMods(const Look& look, const CatalogEntry& e);
    // The game's variants others may host: its own levels or each pack
    // made for it, each with no mod, each one, each two (both orders).
    void eachVariant(const CatalogEntry& plain,
                     const std::function<void(const CatalogEntry&)>& visit) const;
    // A host's game by its fingerprint, among the variants of the games
    // here (made once, before a search); null if none.
    const CatalogEntry* variantFor(std::uint32_t fingerprint);

    // GAME DETAILS' rows choosing how PLAY starts the game (SKILL only
    // with a level chosen: from the title screen, NEW GAME asks).


    // Its folder in the cache (as d_iwad.cpp names it when it starts).
    static std::string cacheName(const CatalogEntry& e);

    // A game in the catalog by its key (nullptr: gone).
    const CatalogEntry* findEntry(const std::string& key) const;

    // CACHE (GAME DETAILS): the game started to make its cache (d_prepare.h),
    // and back here after.
    // (shown: the list drawn as it starts; not between CACHE ALL GAMES' games)
    const CatalogEntry& prepare(const CatalogEntry* chosen, bool shown = true);

    // CACHE: LIMIT's choices (MB; 0: none).
    void turnCacheLimit(int turn);

    static std::string megabytes(std::int64_t bytes);

    // OPTIONS: CACHE.
    void drawCache(const Look& look);
    void drawUpdate(const Look& look);

    // A line typed on the launcher's own keyboard (type_text.cpp), over the
    // screen's lower half; `changed`: told as it is typed. False if left.
    bool typeText(const std::string& title, std::string& text, std::size_t most,
                  platform::Input::TextKind kind = platform::Input::TextKind::Any,
                  const std::function<void(const std::string&)>& changed = {});
    void drawKeyboard(const Look& look, const class Keyboard& keys, const std::string& title,
                      bool blink);
    FontHue keyboardHue_;  // (its colours)
    std::string shotNote_; // a screenshot saved, said until shotUntil_
    // --- OPTIONS: GALLERY (screens/gallery) ----------------------------------
    struct Gallery;
    std::shared_ptr<Gallery> gallery_; // (while it is open)
    void openGallery();
    void closeGallery();
    static int galleryColumns();
    void makeThumb(const Look& look);
    void drawGallery(const Look& look);
    static int galleryKey(const Look& look);
    void galleryNews();
    std::uint64_t shotUntil_ = 0;
    // The pad's buttons down, the stick as the d-pad.
    static std::uint32_t padButtons();

    // The list made from catalog_; files changed in WADS/: looked at again.
    void takeCatalog();
    void refreshCatalog();

    // Wi-Fi up, its progress in status_; false: none, or `cancel` pressed.
    bool bringUpWifi(platform::PadButton cancel);

    // --- OPTIONS: GET MODS (screens/getmods, getmods/) -----------------------
    enum GetTab
    {
        kGetBest,
        kGetSearch,
        kGetMine,
        kGetAdd,
        kGetTabs
    };
    // A level pack or mod in WADS/.
    struct MyMod
    {
        std::string title, kind; // "SCYTHE", "32 MAPS"
        std::string path;        // its folder ("mods/scythe/"), or file
        std::string on;          // the games it is chosen for
        bool pack = true;        // levels (else a gameplay mod): FILTER's TYPE
    };
    // A MY MODS entry's size (its folder's files, or its file), worked out
    // as it is first shown and kept.
    std::int64_t mineSize(const MyMod& m);
    enum PageTab
    {
        kPageInfo,
        kPageReviews, // (not MY MODS')
        kPageReadme,
        kPageTabs
    };
    struct PageLine
    {
        std::string text;
        int stars = 0; // before it
        bool heading = false;
    };
    struct GetMods
    {
        std::vector<ArchiveMod> checked, found; // BEST's and SEARCH's
        std::vector<ArchiveMod> best;           // those of BEST the filter shows
        bool filtering = false;                 // FILTER open
        int filterRow = 0;
        std::vector<MyMod> mineAll, mine;   // MY MODS': all, those the filter shows
        // Their sizes, by path, as each is first shown (a folder's files
        // added up: slow on a memory card, one at a time; made again with
        // the list).
        std::map<std::string, std::int64_t> mineSizes;
        std::vector<ArchiveMod> shownFound; // those of SEARCH's (found) the filter shows
        int tab = kGetBest;
        int row[kGetTabs] = {};
        int armed = -1;             // MY MODS: the row Square was pressed on once
        bool page = false;          // the chosen one's page
        std::string words;          // last searched for
        bool typing = false;        // (the keyboard up)
        std::set<std::string> here; // the folders in WADS/, upper case
        bool online = false;
        int taken = 0;
        std::string note; // what came of the last thing done
        bool good = false;
        // What goes on while the player looks around (getmods/worker).
        Worker worker;
        const ModTask* fetching = nullptr; // the worker's (only its atomics)
        std::deque<ArchiveMod> queue;      // the next ones
        std::string wantSearch;            // asked for once the worker is free
        bool searching = false;
        // The page's tab, and the archive's details for it: whose are here
        // (0: none), and whose are asked for.
        int pageTab = kPageInfo;
        int detailsOf = 0, detailsAsked = 0;
        std::string detailsError;   // ("": answered)
        int detailsLooked = 0;      // the one looked for among the kept ones
        std::set<int> detailsFresh; // asked for since GET MODS was opened
        ModDetails details;
        // What REVIEWS or README scrolls over, made once (linesOf tells what
        // it was made from).
        std::vector<PageLine> lines;
        std::string linesOf;
        int linesTop = 0;        // the first one shown
        bool stopArmed = false;  // pressed once on what stops a download
        bool leaveArmed = false; // (and it was BACK)
        std::uint64_t moved = 0; // when another row was last chosen
        std::string wantedKey;   // the picture looked at (since `moved`)
        // Pictures, by pictureKey: the last few.
        struct Picture
        {
            ModPicture picture;     // (empty: it has none)
            bool unreached = false; // (empty: could not be asked for)
        };
        std::map<std::string, Picture> pictures;
        std::deque<std::string> pictureOrder; // the oldest first
        std::string pictureComing;            // the key of the worker's
        // The one drawn last, in its look's colours.
        std::vector<std::uint8_t> drawn;
        std::string drawnKey;
        const Look* drawnFor = nullptr;
        int drawnWidth = 0;
    };
    GetMods getMods_;
    void openGetMods();
    // The tab's list (MY MODS: none), and how long any tab's is.
    const std::vector<ArchiveMod>& getModsList() const;
    int getModsCount() const;
    void listMyMods();
    void listModsHere(); // (getMods_.here)
    // A pack or mod of WADS/ (its folder's name, or its path), turned on for
    // a game it goes on (the one chosen in the list, if it does), and that
    // game about to start; null: it goes on none here.
    const CatalogEntry* playMod(const std::string& where);
    void deleteMyMod(const MyMod& mod);
    void drawMyMods(const Look& look);
    bool isHere(const ArchiveMod& m) const;
    bool getModsOnline(platform::PadButton cancel);
    void nowOnline();
    void searchMods(platform::PadButton cancel);
    // START on a mod: played, fetched (after those before it), or stopped.
    const CatalogEntry* startMod(const ArchiveMod& mod, platform::PadButton cancel);
    bool isQueued(const ArchiveMod& m) const;
    bool getModsBusy() const { return getMods_.fetching || !getMods_.queue.empty(); }
    // What the worker has done, and what it does next.
    void pollGetMods();
    void modDone(const ModTask& task, bool stopped);
    void searchDone(const AskTask& task);
    void detailsDone(const AskTask& task);
    void askDetails();
    // Whether its details are here (the kept ones read, if there are).
    bool hasDetails(const ArchiveMod& m);
    void getMod(const ArchiveMod& mod, platform::PadButton cancel);
    // BEST's FILTER, kept with the settings; its list made anew (the one
    // chosen stays so, if it is shown).
    static ModFilter modFilter();
    // BEST, SEARCH and MY MODS as the filter shows them (each time one of
    // them, or the filter, changes).
    void filterMods();
    int getModsCountOf(int tab) const;
    // REVIEWS or README of the chosen one: its lines made, drawn, scrolled.
    void makeLines(const Look& look);
    std::vector<std::string> readmeHere(const std::string& where) const;
    void drawLines(const Look& look);
    // Five stars, as many of them lit as the rating says; their width.
    static int drawStars(const Look& look, int x, int y, double rating);
    void closeGetMods();
    void sayGetMods(const std::string& note, bool good);
    // The files of a pack or mod of WADS/ (as playMod's `where`).
    std::vector<std::string> filesOfMod(const std::string& where) const;
    std::string whatModNeeds(const std::string& where) const;
    static std::string pictureKey(const ArchiveMod& m) { return "a" + std::to_string(m.id); }
    static std::string pictureKey(const MyMod& m) { return "w" + m.path; }
    // The next picture worth having, asked for.
    void wantPicture();
    bool askPicture(const ArchiveMod& m);
    const std::vector<std::uint8_t>& gamePalette();
    void keepInMind(const std::string& key, ModPicture picture, bool unreached);
    // A picture of files here, asked for once its row is stayed on.
    void wantLocalPicture(const std::string& key, const std::vector<std::string>& files);
    // Whether `key` is looked at for long enough to be worth asking for.
    bool staysOn(const std::string& key);
    // At x, y, `width` wide, framed: the picture; without it, what is said
    // in its place (`possible`: it may have one).
    void drawPicture(const Look& look, const std::string& key, bool possible, int x, int y,
                     int width);
    // The lists with pictures (GET MODS, a game's MAPS and MODS): at the
    // left the chosen one's picture, its details under it; at the right the
    // names.
    struct NameRow
    {
        std::string title;
        std::string value;                         // at the right ("ON", "45%")
        std::string tag;                           // grey, before the value ("FAN")
        const std::uint8_t* colour = nullptr;      // (chosen: white)
        const std::uint8_t* valueColour = nullptr; //
        bool greyed = false;                       // (chosen too)
    };
    struct Detail
    {
        std::string text;
        const std::uint8_t* colour = nullptr;
        double stars = -1;      // (before the text; < 0: none)
        const char* label = ""; // (before it, in grey: "YEAR: ")
    };
    // (From `top` down to the bottom lines: titledTop() under a page's title.)
    static void drawNames(const Look& look, int count, int at,
                          const std::function<NameRow(int)>& row, int top = listTop());
    // A list to pick from, the same wherever there is one (a game's MAPS and
    // MODS, MY GAMES' choices; screens/picks): its names at the right, the
    // chosen one's picture and details at the left (drawNames, drawChosen),
    // its note on the bottom line. What a pick does is the screen's own: one
    // switches a game's pack, another chooses a draft's.
    struct Pick
    {
        std::string name;
        std::string value;                // at the right: "ON" (the one in use), "OFF"...
        std::string tag;                  // grey, before it: "FAN" (a pack not official)
        bool on = false;                  // (its value in gold)
        bool can = true;                  // it can be picked (else greyed)
        std::string picture;              // its picture's key ("": none)
        std::vector<std::string> files;   // where its picture is
        std::string title;                // over its details: its whole name
        std::vector<std::string> details; // under it: the first in white
        std::string note;                 // the bottom line, it chosen
    };
    void drawPicks(const Look& look, const std::vector<Pick>& picks, int& at, int top = listTop());
    // A pack (or the game's own levels, first: mapRows) for `plain`, `chosen`
    // the one in use; the gameplay mods, `on` those on.
    std::vector<Pick> mapPicks(const CatalogEntry& plain, const std::string& chosen) const;
    std::vector<Pick> modPicks(const CatalogEntry& plain, const std::vector<std::string>& on) const;
    // A game's own files, as it loads them (its picture's).
    static std::vector<std::string> gameFiles(const CatalogEntry& game);
    // (title "": not said again under the picture; key "": no picture.)
    void drawChosen(const Look& look, const std::string& key, bool possible,
                    const std::string& title, const std::vector<Detail>& details,
                    int top = listTop());
    static int pictureWidth() { return V_UiWidth() >= 400 ? ModPicture::kWidth : 104; }
    // Text over lines no wider than `width` (the first `firstLines`:
    // `firstWidth`).
    static std::vector<std::string> wrapped(const Look& look, const std::string& text, int width,
                                            int firstLines = 0, int firstWidth = 0);
    void drawPageTabs(const Look& look, const std::string& title);
    void drawGetPage(const Look& look, const ArchiveMod& m);
    void drawMyPage(const Look& look, const MyMod& m);
    void getModsNote(const Look& look, Footer& footer);
    void drawGetMods(const Look& look);

    // --- GET MODS: ADD MODS, its last tab (screens/addmods, upload/server) --
    std::vector<UploadServer::Known> knownFiles() const;
    // Wi-Fi up, the page opened (or why not: uploadNote_).
    void openUpload(platform::PadButton cancel);
    // The page closed (the Wi-Fi stays: GET MODS' other tabs use it); what
    // came is looked at.
    void closeUpload();
    void drawAddMods(const Look& look);
    std::unique_ptr<UploadServer> upload_; // the page's, while it is open
    std::string uploadHost_;               // its address
    std::string uploadNote_;               // why it is not open
    bool stopArmed_ = false;               // back pressed once as a file arrives
    bool filesChanged_ = false;            // files came or went
    std::string news_;                     // what is new (the list's bottom line)

    static std::string foundMap(const NetGameInfo& info);

    // DETAILS: one found game, all there is to know; Start joins it.
    void drawDetails(const Look& look, const std::string& backKey);

    void drawFound(const Look& look, const std::string& ok, const std::string& backKey);

    // FILTER: a panel over the internet's list.
    void drawFilter(const Look& look);
    // The panel: each thing's name and its choice; `what`: how many it shows.
    using FilterRow = std::pair<const char*, std::string>;
    // FILTER's rows on the tab shown (TYPE first; BEST's all of them).
    std::vector<FilterRow> filterRows() const;
    // FILTER's panel over the tab, if it is open (what it shows, of how many).
    bool drawModFilter(const Look& look);
    static void drawFilterPanel(const Look& look, const std::vector<FilterRow>& rows, int at,
                                const std::string& what);

    // found_: those of allFound_ the filter shows. (The row chosen stays on
    // its game as others come and go, or the filter changes.)
    void refilter();

    // OPTIONS, or its SETTINGS or their KEY BINDINGS.
    void drawSettings(const Look& look);

    // The list.
    void draw();

    NetSetup net_;
    int netRow_ = 0;
    std::array<SavedSlot, SAVESLOTS> saves_{}; // HOST A GAME's START: the entry's
    std::string savesOf_;                      // (its save ID)
    bool savesScanned_ = false;
    ServerList servers_;                 // SERVERS (servers.txt), the last used first
    int serverRow_ = 0;                  // SERVERS' row
    std::vector<std::string> wifiNames_; // WI-FI: the saved connections, by number
    int wifiRow_ = 0;
    int deleteArmed_ = -1;        // the row Square was pressed on once (again deletes)
    std::string savedNote_;       // GAME DETAILS: what Square saved
    std::int64_t cacheBytes_ = 0; // GAME DETAILS: what its cache holds
    int cacheLevels_ = 0;         // and how many levels' geometry
    bool preparing_ = false;      // CACHE chosen (the game starting)
    std::string detailsOf_;       // the game GAME DETAILS was last opened for (key)
    // GAME's LEVEL and SKILL: where PLAY starts it (for the game they were
    // chosen for; not kept). LEVEL 0: the title screen; else MAPnn, or
    // (episode-1)*9+map. SKILL only with a level (NEW GAME asks); HARDCORE
    // with either (a run begun at the level, or by NEW GAME: g_hardcore.h).
    static constexpr int kStartLevel = 0, kStartSkill = 1, kStartHardcore = 2;
    int startLevel_ = 0;
    int startSkill_ = 2; // HURT ME PLENTY
    bool startHardcore_ = false;
    int startRow_ = 0; // of the rows shown
    int startRows() const { return startLevel_ == 0 ? 2 : 3; }
    // The row shown at row: kStartLevel, kStartSkill or kStartHardcore.
    int startRowKind(int row) const { return startLevel_ == 0 && row == 1 ? kStartHardcore : row; }
    // The levels LEVEL goes through after TITLE SCREEN: as HOST A GAME's.
    int startLevels(const CatalogEntry& e) const;
    void changeStart(int row, int turn);
    std::string startValue(const CatalogEntry& e, int row) const;
    // The game's arguments for PLAY (d_main): the level, at once.
    std::vector<std::string> startArguments(const CatalogEntry& e) const;
    // GAME DETAILS' pages (L/R): GAME, PROGRESS (d_records: the game's
    // levels finished at each skill, read as it opens), MAPS, MODS, DEMOS
    // (game/d_demos: those recorded in it).
    static constexpr int kDetailsGame = 0, kDetailsProgress = 1, kDetailsMaps = 2, kDetailsMods = 3,
                         kDetailsDemos = 4;
    static constexpr int kDetailsPageCount = 5;
    static constexpr const char* kDetailsPages[kDetailsPageCount] = {"GAME", "PROGRESS", "MAPS",
                                                                     "MODS", "DEMOS"};
    // DEMOS: the game's, the row chosen, Square pressed once on it (again
    // deletes).
    std::vector<DemoFile> demos_;
    int demoRow_ = 0;
    int demoDeleteArmed_ = -1;
    std::vector<Pick> demoPicks(const CatalogEntry& e) const;
    void drawDemos(const Look& look, const CatalogEntry& e);
    int detailsPage_ = 0;
    int finishedSkill_ = 2; // the skill whose levels are shown (HURT ME PLENTY)
    std::array<std::vector<std::string>, kRecordSkills> finished_;
    // HARDCORE's (Triangle on PROGRESS): the levels finished in runs.
    std::array<std::vector<std::string>, kRecordSkills> hardcoreFinished_;
    bool showHardcore_ = false;
    // PROGRESS's levels shown: the levels finished, or HARDCORE's.
    const std::array<std::vector<std::string>, kRecordSkills>& progressShown() const
    {
        return showHardcore_ ? hardcoreFinished_ : finished_;
    }
    // CACHE's rows.
    static constexpr int kCacheLimit = 0, kCachePrepareAll = 1, kCacheRows = 2;
    int cacheRow_ = 0;
    // UPDATE (screens/update): the newer version looked for and said; the
    // launcher starts it, moves it on each frame, shows what it heard.
    Updater updater_;
    int updateRow_ = 0; // UPDATE's: 0 CHECK FOR UPDATE, 1 DOWNLOAD (a newer one known)
    // UPDATE's question once one is in place: RESTART NOW? (answered: LATER)
    bool restartAnswered_ = false;
    // The list's SELECT: UPDATE TO X.Y.Z? asked (a newer one known), and
    // LATER answered (not asked again till the next start).
    bool updateAsked_ = false;
    bool updateLater_ = false;
    bool updateOffered() const;
    // UPDATE: OTHER VERSIONS: shown; the row chosen; the one asked about
    // (INSTALL X.Y.Z?; -1: none).
    bool versionsOpen_ = false;
    int versionRow_ = 0;
    int versionAsked_ = -1;
    bool restartAsked() const;
    void restartForUpdate();
    // A screen open that uses the Wi-Fi (not taken down under it).
    bool wifiWanted() const;
    std::vector<std::string> netArgs_; // set when MULTIPLAYER starts a game
    std::vector<NetFound> found_;
    std::string loggedFound_; // (logFound's last)
    // CONNECTION last changed (0: settled); kWifiSettleMs after, WI-FI is
    // brought up.
    std::uint32_t wifiChangedAt_ = 0;
    static constexpr std::uint32_t kWifiSettleMs = 1000;
    // GAMES FOUND lists the internet's public servers.
    bool internet_ = false;
    // ONLINE: LIST's ADD A SERVER panel (its row: NAME, ADDRESS, SAVE).
    bool adding_ = false;
    int addRow_ = 0;
    Server addServer_;
    std::string addNote_;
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
    bool details_ = false;      // a game's DETAILS shown
    bool infoFromList_ = false; // (LIST's INFO: DETAILS as the server answers; back: LIST)
    std::string detailsKey_;    // (keyOf)
    std::string joinNote_;      // why the last SEARCH could not start
    std::string status_;        // what SEARCH is doing (drawn while it waits)
    std::map<std::string, std::uint32_t> fingerprints_; // the entries', by key
    // OPTIONS' rows, from the top: each one's name, the screen it opens, and
    // what it is when its name does not say it all.
    struct OptionRow
    {
        const char* name;
        Screen screen;
        const char* note;
    };
    static const std::vector<OptionRow>& optionRows();
    // HELP's topics: QUICK CHAT, CONTROLS; helpOpen_: one shown; fromHelp_:
    // its Cross went to where it is set up (back comes to HELP again).
    static constexpr int kHelpQuickChat = 0, kHelpControls = 1, kHelpShots = 2, kHelpTopics = 3;
    int help_ = 0;
    bool helpOpen_ = false;
    bool fromHelp_ = false;
    // MULTIPLAYER's rows: YOUR NAME, YOUR ICON, SERVERS, QUICK CHAT, NET STATS,
    // WI-FI.
    static constexpr int kPlayerRows = 6;
    int player_ = 0;
    // CUSTOMIZATION: the bots made, the one chosen; a bot made or changed
    // (editingIndex_ -1: a new one), its row, what stopped its SAVE.
    BotList bots_ = BotList::read();
    int botRow_ = 0;
    BotProfile editing_;
    int editingIndex_ = -1;
    static constexpr int kEditName = 0, kEditIcon = 1, kEditSkill = 2, kEditSave = 3, kEditRows = 4;
    int editRow_ = 0;
    std::string editNote_;
    int chatList_ = 0; // QUICK CHAT: 0 CO-OP, 1 DEATHMATCH
    int chatRow_ = 0;
    Screen screen_ = Screen::List;
    int option_ = 0;  // the OPTIONS row chosen
    int setting_ = 0; // the row chosen, of its tab's
    // SETTINGS' tabs: the game's settings page's (but GAME, the game's own),
    // then the launcher's own.
    enum
    {
        kGraphicsTab,
        kSoundTab,
        kControlsTab,
        kLayoutTab,
        kLauncherTab,
        kDebugTab,
        kSettingsTabs
    };
    int settingsTab_ = 0;
    // YOUR ICON's previews, by file and look (empty: not a picture).
    std::map<std::string, std::vector<std::uint8_t>> iconPreviews_;
    std::vector<std::uint8_t> genmidi_; // a bank for WADs without one
    bool genmidiFound_ = false;
    // Doom's menu sounds, read once and kept (they play from these bytes).
    std::map<std::string, std::vector<std::uint8_t>> sounds_;
    int binding_ = 0;                       // the KEY BINDINGS row chosen
    Screen bindingsBack_ = Screen::Options; // where its back button goes
    std::vector<Tab> tabs_;
    int tab_ = 0;
    Catalog catalog_;                           // the games (their mods applied) and mods
    std::map<std::string, CatalogEntry> plain_; // each game without mods, by key
    ModChoices modChoices_;                     // mods.txt
    int modRow_ = 0;                            // MODS' row
    // --- OPTIONS: MY GAMES (screens/mygames) ---------------------------------
    MyGames myGames_; // mygames.txt
    // The player's games in the catalog's groups (a label no group has: a
    // group of its own, after the others), each its game made as it is.
    void placeMyGames();
    // A player's game: `e` (its game with the pack and mods) as it is listed.
    static void asMine(CatalogEntry& e, const MyGame& mine);
    // The list made again, its games changed.
    void relistMyGames();
    // One made or changed: its game, pack, mods, name and label (key ""
    // a new one); the name and label as made from the rest until chosen.
    struct MyDraft
    {
        std::string key, game, maps, name, label, background;
        std::vector<std::string> mods;
        bool named = false, labelled = false;
    };
    MyDraft draft_;
    int myRow_ = 0;    // MY GAMES' row
    int draftRow_ = 0; // its editor's (of draftRows')
    int pickOf_ = 0;   // the row its list is for (kDraftGame...)
    int pickRow_ = 0;  // the list's
    std::vector<Pick> myPicks() const;
    // Whether the row's Cross opens its list (one with a choice to make).
    bool opensList(int row) const;
    // The draft's row as it is now (its list's choice: a pick of myPicks).
    void pickFor(int picked);
    std::string draftNote_;
    static constexpr int kDraftGame = 0, kDraftEdition = 1, kDraftMaps = 2, kDraftMods = 3,
                         kDraftName = 4, kDraftLabel = 5, kDraftBackground = 6, kDraftSave = 7,
                         kDraftRows = 8;
    // BACKGROUND's choices (MyGame::background's), made as its list opens:
    // its game's, every game's (each edition), the packs' and mods' with a
    // title picture, the PNGs in backgrounds/.
    std::vector<std::string> backgrounds_;
    void listBackgrounds();
    std::map<std::string, bool> titled_; // a pack's or mod's files have a title picture
    std::string backgroundName(const std::string& background) const;
    // The look with that background (MyGame::background) over `iwad`'s
    // game, made once; its game's if it has none.
    const Look& lookFor(const std::string& iwad, const std::string& background);
    std::map<std::string, std::unique_ptr<Look>> backgroundLooks_;
    // The look the launcher shows now: the chosen game's, its background if
    // one of the player's; MY GAMES' the one chosen there, its editor's the
    // draft's, BACKGROUND's list the one chosen in it.
    const Look& shownLook();
    // The editor's rows shown (EDITION only for a game with several).
    std::vector<int> draftRows() const;
    // The games one can be made from, as listed: each one's editions
    // (keys); all of them; the draft's game's editions. The packs that go on
    // the draft's (its own levels: ""), the labels (the groups', then the
    // player's).
    std::vector<std::vector<std::string>> myGameRows() const;
    std::vector<std::string> myGameChoices() const;
    std::vector<std::string> draftEditions() const;
    std::vector<std::string> draftMapChoices() const;
    std::vector<std::string> myLabels() const;
    // The group a game is listed in.
    std::string groupOf(const std::string& key) const;
    // The draft as it would play.
    CatalogEntry draftEntry() const;
    void openDraft(const MyGame* mine);
    // Its game another: the pack and mods that go on it kept, the name and
    // label made again unless chosen.
    void draftGame(const std::string& key);
    void draftNamed();
    // A name typed (on the keyboard, from `name` if `fromNow`, else from
    // nothing), cleaned (D_CleanName): kept, and `chosen`, unless empty.
    void typeName(const std::string& title, std::string& name, bool& chosen, std::size_t most,
                  bool fromNow = true);
    void saveDraft();
    void drawMyGames(const Look& look);
    void drawMyGameEdit(const Look& look);
    int mapRow_ = 0; // MAPS' row
    // ONLINE: every variant's fingerprint (eachVariant: its game and mods),
    // and those made for a host's game, kept while the launcher runs.
    struct Variant
    {
        std::string game;
        std::string maps;
        std::vector<std::string> mods;
    };
    std::map<std::uint32_t, Variant> variants_;
    bool variantsKnown_ = false;
    std::map<std::uint32_t, CatalogEntry> joinable_;
    std::vector<Row> allRows_; // ALL's rows, without CURRENTLY PLAYING
    std::string playing_;      // the marked game's key (empty: none)
    int playingRow_ = -1;      // its row in ALL (-1: not shown)
    const CatalogGroup playingHeading_{"CURRENTLY PLAYING", {}};
    std::map<std::string, int> version_; // a game's chosen version, by its first version's key
    std::string fallback_;
    const Look* shown_ = nullptr;

private:
    WadScan wads_; // the WADs scanned (their songs, fonts, fingerprints)

    // A frame's buttons, as run() reads them for the screens' handlers.
    struct Input
    {
        std::uint32_t pressed;       // pressed since the last frame
        platform::PadButton confirm; // Cross, or Circle (Japanese PSPs)
        platform::PadButton cancel;  // the other
        int upDown;                  // -1, 0, 1 (held: repeating)
        bool back;                   // cancel or Triangle
        bool down(platform::PadButton b) const
        {
            return (pressed & static_cast<std::uint32_t>(b)) != 0;
        }
    };
    // Each screen's buttons, once a frame (run): the entry chosen (the
    // launcher ends, playing it), else null.
    const CatalogEntry* handleMultiplayer(const Input& in);
    // (GAME DETAILS' MODS page: up/down the mod, a mod on or off; MAPS:
    // up/down, a pack chosen.)
    void handleMods(const Input& in);
    void handleMaps(const Input& in);
    // DEMOS: a demo chosen to play: the game started with it (null: none).
    const CatalogEntry* handleDemos(const Input& in);
    const CatalogEntry* handleFound(const Input& in);
    const CatalogEntry* handleOptions(const Input& in);
    const CatalogEntry* handleHelp(const Input& in);
    const CatalogEntry* handleCache(const Input& in);
    const CatalogEntry* handleUpdate(const Input& in);
    const CatalogEntry* handleGetMods(const Input& in);
    void handleLines(const Input& in);
    const CatalogEntry* handleGallery(const Input& in);
    void handleModFilter(const Input& in);
    const CatalogEntry* handleMyMods(const Input& in);
    // ADD MODS' buttons, and the server's turn; false: not its own (another
    // tab, BACK).
    bool handleAddMods(const Input& in);
    const CatalogEntry* handleSettings(const Input& in);
    const CatalogEntry* handlePlayer(const Input& in);
    const CatalogEntry* handleCustomize(const Input& in);
    const CatalogEntry* handleBotEdit(const Input& in);
    // A list's up/down (the chosen one's picture asked for), and the one
    // picked: Cross on it (or, `turns`, left/right), else -1.
    int pickedFrom(const Input& in, const std::vector<Pick>& picks, int& at, bool turns = false);
    const CatalogEntry* handleMyGames(const Input& in);
    const CatalogEntry* handleMyGameEdit(const Input& in);
    const CatalogEntry* handleMyGamePick(const Input& in);
    const CatalogEntry* handleWifi(const Input& in);
    const CatalogEntry* handleServers(const Input& in);
    const CatalogEntry* handleQuickChat(const Input& in);
    const CatalogEntry* handleBindings(const Input& in);
    const CatalogEntry* handleGameDetails(const Input& in);
    const CatalogEntry* handleList(const Input& in);
};

} // namespace engine::launcher
