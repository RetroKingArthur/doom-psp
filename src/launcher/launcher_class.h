// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's screens and what they keep (Launcher, run by D_RunLauncher):
// the class shared by the launcher's files, each defining its part.
//
#pragma once

#include "launcher/games/model/arguments.h"
#include "launcher/games/model/bots.h"
#include "launcher/games/model/mods.h"
#include "launcher/games/model/my_games.h"
#include "launcher/network/server_list.h"
#include "launcher/games/model/wad_scan.h"
#include "launcher/games/model/text.h"
#include "launcher/launcher.h"
#include "ui/m_bindings.h"
#include "launcher/games/choice.h"
#include "launcher/look.h"
#include "launcher/games/rows.h"
#include "launcher/games/getmods/archive.h"
#include "launcher/games/getmods/tasks.h"
#include "launcher/update/updater.h"
#include "launcher/games/upload/server.h"
#include "launcher/games/wad_reader.h"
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
#include "launcher/games/install/installation.h"
#include "platform/Platform.h"
#include "render/r_renderer.h"
#include "render/v_buttons.h"
#include "render/v_footer.h"
#include "ui/v_popup.h"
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

namespace engine::network {
class Multiplayer;
} // namespace engine::network

namespace engine::launcher {

class Launcher
{
    // (Declared first: the members below take and return them.)
    enum class Screen
    {
        List,
        Bindings,
        Settings,
        Multiplayer,
        Found,       // GAMES FOUND (joining)
        GameDetails, // the chosen entry's GAME DETAILS
        Player,      // OPTIONS: MULTIPLAYER (your name and icon)
        Servers,     // OPTIONS: MULTIPLAYER: SERVERS
        QuickChat,   // OPTIONS: MULTIPLAYER: QUICK CHAT
        Wifi,        // OPTIONS: MULTIPLAYER: WI-FI (the saved connections)
        Customize,   // ONLINE's OPTIONS: BOTS (the bots made)
        BotEdit,     // ONLINE's OPTIONS: BOTS: a bot made or changed
        Help,        // OPTIONS: HELP (its topics, or one of them)
        GetMods,     // OPTIONS: GET MODS (from the idgames archive)
        Cache,       // OPTIONS: CACHE (its size, its limit, every game's)
        Gallery,     // OPTIONS: GALLERY (the screenshots)
        MyGames,     // MY GAMES, Triangle on the list (the player's own: a game, its pack and mods)
        MyGameEdit,  // MY GAMES: one made or changed
        MyGamePick,  // MY GAMES: a list its row is chosen from
        Update,      // OPTIONS: UPDATE (a newer version: looked for, said)
    };

public:
    explicit Launcher(const Catalog& catalog);
    ~Launcher();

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

    // ONLINE (Circle on the list): joining a game, or (Square there) HOST A
    // GAME of the chosen entry.
    enum NetRow
    {
        kNetGame, // ONLINE's HOST: the game (Cross: its list)
        kNetConnection,
        kNetSearch, // joining: a tab's search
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

    // ONLINE's tabs (L and R): HOST (a game of the one chosen in the
    // list), then where it looks for games. INTERNET, over Wi-Fi, all at
    // once: this network, the saved servers that answer, the master
    // server's public ones (each game's TYPE says which).
    enum JoinTab
    {
        kTabHost,     // HOST A GAME, over the connection chosen there
        kTabAdHoc,    // consoles nearby, without a network
        kTabInternet, // over Wi-Fi
        kTabOptions,  // ONLINE's OPTIONS (Screen::Player: the player, servers...)
        kJoinTabCount
    };
    static constexpr const char* kJoinTabNames[kJoinTabCount] = {"HOST", "AD-HOC", "INTERNET",
                                                                 "OPTIONS"};


    static std::uint64_t nowMs();

    void showFrame();


    // GAMES FOUND on the internet: its FILTER (Square). PLAYERS; GAMES, by
    // what joining them would be (as the rows' colours: PLAYABLE gold,
    // OTHER RULES red, MISSING MODS and LEGACY grey); MOST LAG; TYPE, where
    // they were found (the TYPE column's).
    static constexpr const char* kPlayersNames[] = {"ALL", "EMPTY", "WITH PLAYERS"};
    static constexpr const char* kGamesNames[] = {"ALL", "PLAYABLE", "OTHER RULES", "MISSING MODS",
                                                  "LEGACY"};
    static constexpr int kPingLimits[] = {0, 50, 100, 150, 250};
    static constexpr const char* kTypeNames[] = {"ALL TYPES", "NETWORK", "SAVED", "INTERNET"};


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


    // --- SERVERS: saved servers, by name -------------------------------------

    // (The saved servers: servers_, a ServerList, model/servers.)

    // (The bots made: bots_, a BotList, model/bots.)

    // The bot edited kept (a name no other bot has), back to the list.
    void saveBot();

    // Bot `index` gone: HOST A GAME's places keep the others.
    void deleteBot(int index);


    // A server first (new, or moved up: the last used first), chosen.
    void putFirst(Server server); // (a copy: it may be one of servers_)

    // A server's name and address, on the keyboard; false if left.
    bool editServer(Server& server);

    // The maps a game can start on: MAP01 to MAP32, or E1M1 to the last
    // episode's ninth (the first with the shareware; the fourth with
    // Ultimate Doom; further for an add-on starting beyond, as SIGIL's
    // fifth).
    int lastEpisode(const CatalogEntry& e) const;


    // The saves of the entry HOST A GAME is for (its slots, read once: the
    // PSP's system reads each a moment).
    struct SavedSlot
    {
        bool used = false;
        SaveSummary summary;
    };
    void scanSaves(const CatalogEntry& e);

    std::string savedGameName(const CatalogEntry& e, int slot) const;


    // Bot n's (1 the first made): its skill, BOT SKILL's for all, else its
    // own (0 EASY .. 4 NIGHTMARE); its name; its icon.
    const BotProfile& botOf(int bot) const;
    int botSkill(int bot) const;
    std::string botName(int bot) const;
    static constexpr const char* kBotSkills[] = {"EASY", "NORMAL", "HARD", "VERY HARD",
                                                 "NIGHTMARE"};

    // -bot's arguments for bot n in place `slot` (0-3).
    std::vector<std::string> botArguments(int slot, int bot) const;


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
    // OPTIONS: SYSTEM's rows, in the order shown (kSystemRows): the screens
    // it opens, then the debug settings.
    enum class SystemRow
    {
        Cache,
        Gallery,
        Update,
        Help,
        DebugOptions, // more figures with SHOW FPS, and HW TEST
        Logging,      // doom.log
    };
    static constexpr SystemRow kSystemRows[] = {SystemRow::Cache,        SystemRow::Gallery,
                                                SystemRow::Update,       SystemRow::Help,
                                                SystemRow::DebugOptions, SystemRow::Logging};
    SettingRow systemRow(SystemRow row);
    void changeSystemRow(SystemRow row);

    // How the parts every screen shares (render/v_tabs, v_footer) are
    // written: the launcher's font, on this look.
    static V_Font fontOn(const Look& look);
    // `titles`' tab bar, `current` underlined (ONLINE's too).
    static void drawTabBar(const Look& look, const std::vector<std::string>& titles, int current,
                           int y = V_TopTabRowY());


    // ONLINE's lists (its tabs' and the games found): rows kOnlineRow apart,
    // a line between each (no frame), drawn even with nothing in them; room
    // kept under them for the Wi-Fi line.
    static constexpr int kOnlineRow = 12;
    static constexpr int kPanelLeft = 10;

    // The games lists' columns: NAME from kColName; the others from the
    // right (network/: TYPE, ADDRESS, PING, PLAYERS).
    static constexpr int kColName = 24;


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

    // ONLINE's OPTIONS: BOTS, the bots made (each one's skill at the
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
    // A game's own (INFO's GALLERY: those of `key`, kShotsIndex's), or all
    // ("": OPTIONS: SYSTEM's).
    void openGalleryOf(const std::string& key);
    void closeGallery();
    static int galleryColumns();
    void makeThumb(const Look& look);
    // (top: where the pictures begin; INFO's tab under its title.)
    void drawGallery(const Look& look, int top = listTop() + 8);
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
        std::vector<MyMod> mineAll, mine; // MY MODS': all, those the filter shows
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


    // The panel: each thing's name and its choice; `what`: how many it shows.
    using FilterRow = std::pair<const char*, std::string>;
    // FILTER's rows on the tab shown (TYPE first; BEST's all of them).
    std::vector<FilterRow> filterRows() const;
    // FILTER's panel over the tab, if it is open (what it shows, of how many).
    bool drawModFilter(const Look& look);
    static void drawFilterPanel(const Look& look, const std::vector<FilterRow>& rows, int at,
                                const std::string& what);


    // OPTIONS, or its SETTINGS or their KEY BINDINGS.
    void drawSettings(const Look& look);

    // The list.
    void draw();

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
                         kDetailsDemos = 4, kDetailsBots = 5, kDetailsGallery = 6;
    static constexpr int kDetailsPageCount = 7;
    static constexpr const char* kDetailsPages[kDetailsPageCount] = {
        "GAME", "PROGRESS", "MAPS", "MODS", "DEMOS", "BOTS", "GALLERY"};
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
    std::string status_;               // what SEARCH is doing (drawn while it waits)
    std::map<std::string, std::uint32_t> fingerprints_; // the entries', by key
    // HELP's topics: QUICK CHAT, CONTROLS; helpOpen_: one shown; fromHelp_:
    // its Cross went to where it is set up (back comes to HELP again).
    static constexpr int kHelpQuickChat = 0, kHelpControls = 1, kHelpShots = 2, kHelpTopics = 3;
    int help_ = 0;
    bool helpOpen_ = false;
    bool fromHelp_ = false;
    // ONLINE's OPTIONS (Screen::Player), its rows.
    enum PlayerRow : int
    {
        kPlayerName,
        kPlayerIcon,
        kPlayerServers,
        kPlayerQuickChat,
        kPlayerBots,
        kPlayerNetStats,
        kPlayerWifi,
        kPlayerRows
    };
    int player_ = kPlayerName;
    // ONLINE's OPTIONS: BOTS: the bots made, the one chosen; a bot made or changed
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
    int setting_ = 0; // the row chosen, of its tab's
    // OPTIONS' tabs (Square on the list): the game's settings page's (but
    // LAYOUT and GAME, the game's own), then the launcher's own, then SYSTEM.
    enum
    {
        kGraphicsTab,
        kSoundTab,
        kControlsTab,
        kLauncherTab,
        kSystemTab,
        kSettingsTabs
    };
    int settingsTab_ = 0;
    // YOUR ICON's previews, by file and look (empty: not a picture).
    std::map<std::string, std::vector<std::uint8_t>> iconPreviews_;
    std::vector<std::uint8_t> genmidi_; // a bank for WADs without one
    bool genmidiFound_ = false;
    // Doom's menu sounds, read once and kept (they play from these bytes).
    std::map<std::string, std::vector<std::uint8_t>> sounds_;
    int binding_ = 0; // the KEY BINDINGS row chosen
    // KEY BINDINGS' list to choose from: open on binding_'s row, the choice
    // being chosen.
    bool bindingList_ = false;
    int bindingAt_ = 0;
    // KEY BINDINGS' rows, each chosen from its list (START's fixed).
    static std::vector<SettingRow> bindingRows();
    Screen bindingsBack_ = Screen::Settings; // where its back button goes
    std::vector<Tab> tabs_;
    int tab_ = 0;
    Catalog catalog_;                           // the games (their mods applied) and mods
    std::map<std::string, CatalogEntry> plain_; // each game without mods, by key
    ModChoices modChoices_;                     // mods.txt
    int modRow_ = 0;                            // MODS' row
    // --- MY GAMES, Triangle on the list (screens/mygames) -------------------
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
    std::vector<Row> allRows_;           // ALL's rows
    std::map<std::string, int> version_; // a game's chosen version, by its first version's key
    std::string fallback_;
    const Look* shown_ = nullptr;

private:
    // ONLINE (src/online): a launcher of its own, its screens' state its
    // own, reaching this one for what they share.
    friend class network::Multiplayer;
    std::unique_ptr<network::Multiplayer> multiplayer_;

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
    // (GAME DETAILS' MODS page: up/down the mod, a mod on or off; MAPS:
    // up/down, a pack chosen.)
    void handleMods(const Input& in);
    void handleMaps(const Input& in);
    // DEMOS: a demo chosen to play: the game started with it (null: none).
    const CatalogEntry* handleDemos(const Input& in);
    const CatalogEntry* handleHelp(const Input& in);
    const CatalogEntry* handleCache(const Input& in);
    const CatalogEntry* handleUpdate(const Input& in);
    const CatalogEntry* handleGetMods(const Input& in);
    void handleLines(const Input& in);
    // (inTab: INFO's GALLERY: back to the list, L and R INFO's.)
    const CatalogEntry* handleGallery(const Input& in, bool inTab = false);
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
