// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: see launcher.h.
//
// Nothing of the game is loaded yet, so it reads what it shows straight
// from the WAD files: the palette, the dimming colour map, the title
// picture and the menu font of the selected entry's game.
//
#include "launcher/launcher.h"
#include "launcher/bindings.h"
#include "launcher/choice.h"
#include "launcher/launcher_class.h"
#include "launcher/look.h"
#include "launcher/rows.h"
#include "launcher/wad_reader.h"

#include "core/doomdef.h"
#include "core/m_argv.h"
#include "game/d_autotest.h"
#include "game/d_cache.h"
#include "game/d_icon.h"
#include "game/d_player.h"
#include "game/d_records.h"
#include "game/g_game.h"
#include "game/m_quickchat.h"
#include "game/m_misc.h"
#include "game/m_settings.h"
#include "install/installation.h"
#include "platform/Platform.h"
#include "render/r_hw.h"
#include "render/v_buttons.h"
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
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <strings.h>

namespace engine {

using namespace launcher;

namespace {

// ---------------------------------------------------------------------------
// The list
// ---------------------------------------------------------------------------

} // namespace

namespace launcher {

Launcher::Launcher(const std::vector<CatalogGroup>& catalog)
{
    Tab all{"ALL", {}};
    for (const CatalogGroup& g : catalog) {
        if (g.entries.empty())
            continue;
        Tab tab{g.title, {}};
        all.rows.push_back({&g, {}});
        for (const CatalogEntry& e : g.entries) {
            // A version of the game just listed joins its row.
            Row& last = tab.rows.empty() ? all.rows.back() : tab.rows.back();
            if (!e.version.empty() && last.isGame() && last.versions[0]->title == e.title &&
                !last.versions[0]->version.empty()) {
                tab.rows.back().versions.push_back(&e);
                all.rows.back().versions.push_back(&e);
                continue;
            }
            all.rows.push_back({nullptr, {&e}});
            tab.rows.push_back({nullptr, {&e}});
        }
        tabs_.push_back(std::move(tab));
    }
    allRows_ = all.rows;
    tabs_.insert(tabs_.begin(), std::move(all));
    playing_ = keyIn(playingPath());
    showPlaying();
    // The fallback look: the first game that has one.
    for (const Row& r : tabs_[0].rows)
        for (const CatalogEntry* e : r.versions)
            if (fallback_.empty() && !e->iwad.empty() && lookOf(e->iwad).ok)
                fallback_ = e->iwad;
    // The font for every game's look (SETTINGS: FONT).
    applyFont();
    // Each tab starts at the game marked CURRENTLY PLAYING, or else the
    // one chosen last time, or else its first playable game (else its
    // first); the launcher opens on ALL, where the marked game is the
    // first.
    const std::string key = playingRow_ >= 0 ? playing_ : rememberedKey();
    for (Tab& tab : tabs_) {
        int first = -1;
        int playable = -1;
        int remembered = -1;
        for (int i = 0; i < static_cast<int>(tab.rows.size()); ++i) {
            const Row& row = tab.rows[static_cast<std::size_t>(i)];
            for (std::size_t v = 0; v < row.versions.size(); ++v) {
                const CatalogEntry* e = row.versions[v];
                if (first < 0)
                    first = i;
                if (playable < 0 && !e->needs)
                    playable = i;
                if (e->key == key) {
                    remembered = i;
                    version_[row.versions[0]->key] = static_cast<int>(v);
                }
            }
        }
        tab.selected = remembered >= 0 ? remembered : playable >= 0 ? playable : first;
    }
    if (playingRow_ >= 0)
        tabs_[0].selected = playingRow_;
    tab_ = 0;
}

auto Launcher::run() -> const CatalogEntry&
{
    I_InitGraphics();
    // Sound from the start (SETTINGS: MUSIC, SOUNDS); left running for
    // the game.
    I_StartLauncherAudio();
    playMusic();
    // Every WAD checked once, as the launcher starts (scan.cache: what is
    // unchanged is not read again): songs, fonts and the games'
    // fingerprints, which ONLINE and hosting then take as they are.
    scanWads();
    // CACHE ALL GAMES: the next game waiting, its cache made at once.
    for (std::string key = DC_NextPrepare(); !key.empty(); key = DC_NextPrepare())
        if (const CatalogEntry* next = findEntry(key); next && !next->needs)
            return prepare(next);
    const bool crossConfirms = platform::input().confirmButton() == platform::ConfirmButton::South;
    const auto confirm = crossConfirms ? platform::PadButton::South : platform::PadButton::East;
    const auto cancel = crossConfirms ? platform::PadButton::East : platform::PadButton::South;
    std::uint32_t previous = ~0u; // nothing counts as pressed until released once
    int held = 0;
    // A network game has ended: hosted, back to the game's DETAILS;
    // started from ONLINE, back there (on its tab; a game joined,
    // searched for again).
    if (const int back = M_Settings().online_return) {
        M_EditSettings().online_return = 0;
        M_SaveDefaults();
        if (back == 3) {
            openDetails();
        } else {
            openMultiplayer(false);
            if (back == 1)
                startBrowse(cancel);
        }
    }
    for (;;) {
        // HOME (the system's quit): out at once, the log written (the
        // system ends a program that takes too long, log or not).
        if (platform::system().quitRequested())
            platform::system().exit();
        const Screen before = screen_;
        const platform::PadState pad = platform::input().poll();
        std::uint32_t buttons = pad.buttons;
        if (pad.stickY < -0.5f)
            buttons |= static_cast<std::uint32_t>(platform::PadButton::Up);
        if (pad.stickY > 0.5f)
            buttons |= static_cast<std::uint32_t>(platform::PadButton::Down);
        if (pad.stickX < -0.5f)
            buttons |= static_cast<std::uint32_t>(platform::PadButton::Left);
        if (pad.stickX > 0.5f)
            buttons |= static_cast<std::uint32_t>(platform::PadButton::Right);
        const std::uint32_t pressed = buttons & ~previous;
        previous = buttons;
        auto down = [&](platform::PadButton b) {
            return (pressed & static_cast<std::uint32_t>(b)) != 0;
        };
        auto holding = [&](platform::PadButton b) {
            return (buttons & static_cast<std::uint32_t>(b)) != 0;
        };

        // Up/down repeat while held.
        const bool vertical =
            holding(platform::PadButton::Up) || holding(platform::PadButton::Down);
        held = vertical ? held + 1 : 0;
        const bool repeat = held > 18 && held % 4 == 0;
        const int upDown =
            (down(platform::PadButton::Down) || (repeat && holding(platform::PadButton::Down))) ? 1
            : (down(platform::PadButton::Up) || (repeat && holding(platform::PadButton::Up)))   ? -1
                                                                                                : 0;
        const bool back = down(cancel) || down(platform::PadButton::North);

        if (screen_ == Screen::Multiplayer) {
            // CONNECTION settled on WI-FI: the remembered network begun.
            if (wifiChangedAt_ != 0 && nowMs() - wifiChangedAt_ >= kWifiSettleMs) {
                wifiChangedAt_ = 0;
                if (net_.wifi)
                    I_WifiPrepare();
            }
            const std::vector<NetRow> rows = netRows();
            if (!adding_)
                netRow_ = std::clamp(netRow_ + upDown, 0, static_cast<int>(rows.size()) - 1);
            const NetRow row = rows[static_cast<std::size_t>(netRow_)];
            const int turn = down(platform::PadButton::Right)  ? 1
                             : down(platform::PadButton::Left) ? -1
                                                               : 0;
            const bool joining = !net_.host && setUpServer_.empty();
            if (joining && adding_) {
                // LIST's ADD A SERVER (a panel): NAME and ADDRESS typed,
                // SAVE keeps it, chosen; Circle leaves it.
                addRow_ = std::clamp(addRow_ + upDown, 0, 2);
                if (down(cancel)) {
                    adding_ = false;
                } else if (down(confirm)) {
                    addServer();
                }
            } else if (joining) {
                // ONLINE: L and R the tab; Triangle searches (LIST:
                // asks the server chosen; Square adds one; Cross, its
                // game's DETAILS); Cross and START otherwise wait for
                // a game found.
                if (row == kNetList && !servers_.empty())
                    net_.address = netRow_;
                const int shoulder = down(platform::PadButton::RShoulder)   ? 1
                                     : down(platform::PadButton::LShoulder) ? -1
                                                                            : 0;
                if (shoulder != 0) {
                    setJoinTab((joinTab() + shoulder + kJoinTabCount) % kJoinTabCount);
                    sound("DSPSTOP");
                } else if (joinTab() == kTabList && down(platform::PadButton::West)) {
                    adding_ = true;
                    addRow_ = 0;
                    addServer_ = Server{};
                    addNote_.clear();
                    sound("DSPISTOL");
                } else if (joinTab() == kTabList && down(confirm) && chosenServer()) {
                    // INFO: the server asked, its game's DETAILS shown
                    // as it answers (back: LIST again).
                    startBrowse(cancel);
                    infoFromList_ = screen_ == Screen::Found;
                } else if (down(cancel)) { // (Triangle: SEARCH here, not back)
                    I_WifiCancel();        // (no network game after all)
                    wifiChangedAt_ = 0;
                    screen_ = Screen::List;
                } else if (down(platform::PadButton::North)) {
                    infoFromList_ = false;
                    startBrowse(cancel); // (or why not, below)
                }
            } else if (turn) {
                changeNet(row, turn);
            }
            if (!joining && back && !setUpServer_.empty()) {
                setUpServer_.clear();
                screen_ = Screen::Found;
            } else if (!joining && back) {
                // (HOST A GAME: back to the game's DETAILS)
                I_WifiCancel(); // (no network game after all)
                wifiChangedAt_ = 0;
                openDetails();
            } else if (!joining && down(platform::PadButton::Start)) {
                // Host or join: the game starts with the network's
                // arguments (sys/i_net), its lobby first.
                const CatalogEntry& chosen = entry();
                if (!setUpServer_.empty())
                    I_BrowseStop(true); // (Wi-Fi stays up for the game)
                M_WriteFile(choicePath().c_str(), chosen.key.data(),
                            static_cast<int>(chosen.key.size()));
                netArgs_ = netArguments(chosen);
                // (When the game ends: hosted, back to the game's
                // DETAILS; a server set up, to ONLINE.)
                M_EditSettings().online_return = setUpServer_.empty() ? 3 : 2;
                M_SaveDefaults();
                sound("DSPISTOL");
                draw(&chosen);
                platform::video().present(screens[0]);
                AT_Frame();
                return chosen;
            }
        } else if (screen_ == Screen::Found) {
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
                if (down(cancel) && infoFromList_) {
                    backToList();
                } else if (down(cancel)) {
                    details_ = false;
                    savedNote_.clear();
                } else if (down(platform::PadButton::Start)) {
                    // (an empty server: SET UP THE GAME, the rest joined)
                    const NetFound* game = detailsGame();
                    if (game && emptyServer(*game)) {
                        details_ = false;
                        openServerSetup(*game);
                    } else {
                        toJoin = game;
                    }
                } else if (down(platform::PadButton::West)) {
                    // SAVE SERVER: its host, by the host's name.
                    if (const NetFound* game = detailsGame(); game && !game->address.empty()) {
                        const Server* kept = chosenServer();
                        const std::string keptAddress = kept ? kept->address : "";
                        Server server;
                        server.address = game->address;
                        server.name = D_CleanName(game->info.host.empty() ? game->info.title
                                                                          : game->info.host);
                        servers_ = readServers();
                        // (one saved already keeps the name you gave it)
                        const auto known =
                            std::find_if(servers_.begin(), servers_.end(), [&](const Server& s) {
                                return s.address == server.address;
                            });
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
                filterRow_ = std::clamp(filterRow_ + upDown, 0, 2);
                const int change = down(platform::PadButton::Right)  ? 1
                                   : down(platform::PadButton::Left) ? -1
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
                if (down(confirm) || down(cancel) || down(platform::PadButton::West)) {
                    filtering_ = false;
                    sound("DSPISTOL");
                }
            } else {
                foundRow_ = std::clamp(foundRow_ + upDown, 0,
                                       std::max(0, static_cast<int>(found_.size()) - 1));
                const int shoulder = down(platform::PadButton::RShoulder)   ? 1
                                     : down(platform::PadButton::LShoulder) ? -1
                                                                            : 0;
                if (down(cancel) && infoFromList_) {
                    backToList();
                } else if (down(cancel)) {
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
                } else if (internet_ && down(platform::PadButton::West)) {
                    filtering_ = true;
                    filterRow_ = 0;
                    sound("DSPISTOL");
                } else if (down(platform::PadButton::North)) {
                    I_BrowseAgain();
                    allFound_.clear();
                    found_.clear();
                    foundRow_ = 0;
                    searching_ = true;
                    searchSince_ = nowMs();
                } else if (down(confirm) && !found_.empty()) {
                    details_ = true;
                    savedNote_.clear();
                    detailsKey_ = keyOf(found_[static_cast<std::size_t>(foundRow_)]);
                } else if (down(platform::PadButton::Start) && !found_.empty()) {
                    // (an empty server: SET UP THE GAME, the rest joined)
                    const NetFound& game = found_[static_cast<std::size_t>(foundRow_)];
                    if (emptyServer(game))
                        openServerSetup(game);
                    else
                        toJoin = &game;
                }
            }
            if (toJoin && !entryForFound(*toJoin))
                I_Printf("launcher: %s not installed here: cannot join it\n",
                         toJoin->info.title.c_str());
            if (toJoin) {
                if (const CatalogEntry* chosen = entryForFound(*toJoin)) {
                    I_BrowseStop(true); // (Wi-Fi stays up for the game)
                    sound("DSPISTOL");
                    M_WriteFile(choicePath().c_str(), chosen->key.data(),
                                static_cast<int>(chosen->key.size()));
                    if (net_.wifi)
                        netArgs_ = {"-connect", toJoin->address};
                    else
                        netArgs_ = {"-local", "-join"}; // (the first of that game nearby)
                    // (Back to ONLINE when the game ends, searching again.)
                    M_EditSettings().online_return = 1;
                    M_SaveDefaults();
                    draw(chosen);
                    platform::video().present(screens[0]);
                    AT_Frame();
                    return *chosen;
                }
            }
        } else if (screen_ == Screen::Options) {
            // The options menu: KEY BINDINGS, SETTINGS, MULTIPLAYER, HELP.
            option_ = std::clamp(option_ + upDown, 0, kOptionCount - 1);
            if (down(confirm) || down(platform::PadButton::Start)) {
                fromHelp_ = false;
                helpOpen_ = false;
                screen_ = option_ == 0   ? Screen::Bindings
                          : option_ == 1 ? Screen::Settings
                          : option_ == 2 ? Screen::Player
                          : option_ == 3 ? Screen::Customize
                          : option_ == 4 ? Screen::Cache
                                         : Screen::Help;
                if (screen_ == Screen::Customize) {
                    bots_ = readBots();
                    botRow_ = 0;
                    deleteArmed_ = -1;
                }
                if (screen_ == Screen::Cache) {
                    cacheRow_ = 0;
                    cacheBytes_ = DC_TotalBytes();
                }
            } else if (back) {
                screen_ = Screen::List;
            }
        } else if (screen_ == Screen::Help) {
            // HELP: a topic (Cross opens it); in one, Cross goes to where
            // it is set up (its back comes here again).
            if (!helpOpen_) {
                help_ = std::clamp(help_ + upDown, 0, kHelpTopics - 1);
                if (down(confirm)) {
                    helpOpen_ = true;
                    sound("DSPISTOL");
                } else if (back) {
                    screen_ = Screen::Options;
                }
            } else if (down(confirm)) {
                fromHelp_ = true;
                if (help_ == kHelpQuickChat) {
                    chatRow_ = 0;
                    deleteArmed_ = -1;
                    screen_ = Screen::QuickChat;
                } else if (help_ == kHelpControls) {
                    binding_ = 0;
                    screen_ = Screen::Bindings;
                }
            } else if (back) {
                helpOpen_ = false;
            }
        } else if (screen_ == Screen::Cache) {
            // CACHE: LIMIT (left/right), CACHE ALL GAMES (Cross). (Never
            // cleared: the LIMIT lets the oldest go; a game's files
            // changed, its cache is made again.)
            cacheRow_ = std::clamp(cacheRow_ + upDown, 0, kCacheRows - 1);
            const int turn = down(platform::PadButton::Right)  ? 1
                             : down(platform::PadButton::Left) ? -1
                                                               : 0;
            if (cacheRow_ == kCacheLimit && (turn || down(confirm))) {
                turnCacheLimit(turn ? turn : 1);
                sound("DSSTNMOV");
            } else if (cacheRow_ == kCachePrepareAll && down(confirm)) {
                M_SaveDefaults();
                std::vector<std::string> keys;
                std::vector<std::string> games;
                for (const Row& row : allRows_)
                    for (const CatalogEntry* e : row.versions) {
                        games.push_back(cacheName(*e));
                        if (!e->needs && std::find(keys.begin(), keys.end(), e->key) == keys.end())
                            keys.push_back(e->key);
                    }
                // The cache swept first (an older build's files, those
                // of games no longer listed): the launcher's start
                // checks nothing, preparing does.
                DC_Sweep(games);
                DC_QueuePrepare(keys);
                for (std::string key = DC_NextPrepare(); !key.empty(); key = DC_NextPrepare())
                    if (const CatalogEntry* next = findEntry(key); next && !next->needs)
                        return prepare(next);
            }
            if (back) {
                M_SaveDefaults();
                screen_ = Screen::Options;
            }
        } else if (screen_ == Screen::Settings) {
            // SCREEN, SMOOTHING (the game's, as its Controls & Display
            // menu: used as it starts), MUSIC (a WAD's, or none), SONG
            // (its songs), SOUNDS, DEBUG OPTIONS: left/right change,
            // Cross turns on and off.
            setting_ = std::clamp(setting_ + upDown, 0, kSettingRows - 1);
            const int turn = down(platform::PadButton::Right)  ? 1
                             : down(platform::PadButton::Left) ? -1
                             : down(confirm)                   ? 1
                                                               : 0;
            if (turn) {
                if (setting_ == kSettingScreen) {
                    // 4:3, WIDE, FULL in turn (the setting's 1, 2, 0).
                    static const int kOrder[] = {1, 2, 0};
                    int at = 0;
                    while (at < 2 && kOrder[at] != M_Settings().video_keep_aspect)
                        ++at;
                    M_EditSettings().video_keep_aspect = kOrder[(at + (turn > 0 ? 1 : 2)) % 3];
                } else if (setting_ == kSettingSmooth)
                    M_EditSettings().video_smooth = !M_Settings().video_smooth;
                else if (setting_ == kSettingMusicOn) {
                    M_EditSettings().launcher_music = !M_Settings().launcher_music;
                    playMusic();
                } else if (setting_ == kSettingMusic)
                    changeMusic(turn);
                else if (setting_ == kSettingSong)
                    changeSong(turn);
                else if (setting_ == kSettingSounds)
                    M_EditSettings().launcher_sounds = !M_Settings().launcher_sounds;
                else if (setting_ == kSettingFont)
                    changeFont(turn);
                else if (setting_ == kSettingLogging) {
                    M_EditSettings().debug_logging = !M_Settings().debug_logging;
                    platform::system().setLogging(M_Settings().debug_logging != 0);
                } else
                    M_EditSettings().debug_options = !M_Settings().debug_options;
                sound("DSSTNMOV");
            }
            if (back) {
                M_SaveDefaults();
                screen_ = Screen::Options;
            }
        } else if (screen_ == Screen::Player) {
            // MULTIPLAYER: YOUR NAME (Cross: the keyboard), YOUR ICON
            // (left/right).
            player_ = std::clamp(player_ + upDown, 0, kPlayerRows - 1);
            const int turn = down(platform::PadButton::Right)  ? 1
                             : down(platform::PadButton::Left) ? -1
                             : down(confirm)                   ? 1
                                                               : 0;
            if (player_ == 0 && down(confirm)) {
                typeName();
            } else if (player_ == 2 && (down(confirm) || down(platform::PadButton::Start))) {
                servers_ = readServers();
                serverRow_ = 0;
                deleteArmed_ = -1;
                screen_ = Screen::Servers;
            } else if (player_ == 3 && (down(confirm) || down(platform::PadButton::Start))) {
                chatRow_ = 0;
                deleteArmed_ = -1;
                screen_ = Screen::QuickChat;
            } else if (player_ == 4 && turn) {
                M_EditSettings().net_stats = !M_Settings().net_stats;
                sound("DSSTNMOV");
            } else if (player_ == 5 && down(confirm)) {
                openWifi();
            } else if (player_ == 5 && turn) {
                M_EditSettings().wifi_ask = !M_Settings().wifi_ask;
                sound("DSSTNMOV");
            } else if (player_ == 1 && turn) {
                changeIcon(turn);
                sound("DSSTNMOV");
            }
            if (back) {
                M_SaveDefaults();
                screen_ = Screen::Options;
            }
        } else if (screen_ == Screen::Customize) {
            // CUSTOMIZATION: BOTS: Triangle makes one, Cross edits,
            // Square deletes (pressed again: a slip is not a loss).
            const int count = static_cast<int>(bots_.size());
            const int before = botRow_;
            botRow_ = std::clamp(botRow_ + upDown, 0, std::max(0, count - 1));
            if (botRow_ != before)
                deleteArmed_ = -1;
            if (down(platform::PadButton::North)) {
                if (bots_.size() < kMaxBots) {
                    editing_ = BotProfile{newBotName(), 2, ""};
                    editingIndex_ = -1;
                    editRow_ = 0;
                    editNote_.clear();
                    screen_ = Screen::BotEdit;
                }
                deleteArmed_ = -1;
            } else if (down(confirm) && count > 0) {
                editing_ = bots_[static_cast<std::size_t>(botRow_)];
                editingIndex_ = botRow_;
                editRow_ = 0;
                editNote_.clear();
                deleteArmed_ = -1;
                screen_ = Screen::BotEdit;
            } else if (down(platform::PadButton::West) && count > 0) {
                if (deleteArmed_ == botRow_) {
                    deleteBot(botRow_);
                    botRow_ =
                        std::clamp(botRow_, 0, std::max(0, static_cast<int>(bots_.size()) - 1));
                    deleteArmed_ = -1;
                    sound("DSPISTOL");
                } else {
                    deleteArmed_ = botRow_;
                }
            } else if (down(cancel)) {
                deleteArmed_ = -1;
                screen_ = Screen::Options;
            }
        } else if (screen_ == Screen::BotEdit) {
            // A bot made or changed: NAME (Cross: the keyboard), ICON and
            // SKILL (left/right), SAVE (Cross, or START anywhere).
            editRow_ = std::clamp(editRow_ + upDown, 0, kEditRows - 1);
            if (upDown)
                editNote_.clear();
            const int turn = down(platform::PadButton::Right)  ? 1
                             : down(platform::PadButton::Left) ? -1
                             : down(confirm)                   ? 1
                                                               : 0;
            if (editRow_ == kEditName && down(confirm)) {
                std::string name = editing_.name;
                if (platform::input().editText("BOT'S NAME", name, kMaxPlayerName)) {
                    name = D_CleanName(name);
                    if (!name.empty())
                        editing_.name = name;
                }
            } else if (editRow_ == kEditIcon && turn) {
                editing_.icon = nextIcon(editing_.icon, turn);
                sound("DSSTNMOV");
            } else if (editRow_ == kEditSkill && turn) {
                editing_.skill = (std::clamp(editing_.skill, 0, 4) + turn + 5) % 5;
                sound("DSSTNMOV");
            } else if ((editRow_ == kEditSave && down(confirm)) ||
                       down(platform::PadButton::Start)) {
                saveBot();
            } else if (down(cancel)) {
                screen_ = Screen::Customize;
            }
        } else if (screen_ == Screen::Wifi) {
            // WI-FI: Cross uses the connection (or ASK EVERY TIME),
            // Square forgets the one remembered.
            const std::vector<int> rows = wifiRows();
            wifiRow_ = std::clamp(wifiRow_ + upDown, 0, static_cast<int>(rows.size()) - 1);
            const int number = rows[static_cast<std::size_t>(wifiRow_)];
            if (down(confirm)) {
                if (number > 0) {
                    setText(M_EditSettings().wifi_name,
                            wifiNames_[static_cast<std::size_t>(number - 1)]);
                    M_EditSettings().wifi_ask = 0;
                } else {
                    M_EditSettings().wifi_ask = 1;
                }
                sound("DSPISTOL");
            } else if (down(platform::PadButton::West) && *M_Settings().wifi_name) {
                setText(M_EditSettings().wifi_name, "");
                M_EditSettings().wifi_ask = 0;
                sound("DSSTNMOV");
            }
            if (back) {
                M_SaveDefaults();
                screen_ = Screen::Player;
            }
        } else if (screen_ == Screen::Servers) {
            // SERVERS: Triangle adds one, Cross edits, Square deletes
            // (pressed again: a slip is not a loss).
            const int count = static_cast<int>(servers_.size());
            const int before = serverRow_;
            serverRow_ = std::clamp(serverRow_ + upDown, 0, std::max(0, count - 1));
            if (serverRow_ != before)
                deleteArmed_ = -1;
            if (down(platform::PadButton::North)) {
                Server added;
                if (editServer(added)) {
                    putFirst(added);
                    serverRow_ = 0;
                }
                deleteArmed_ = -1;
            } else if (down(confirm) && count > 0) {
                Server& server = servers_[static_cast<std::size_t>(serverRow_)];
                Server edited = server;
                if (editServer(edited)) {
                    server = edited;
                    writeServers();
                }
                deleteArmed_ = -1;
            } else if (down(platform::PadButton::West) && count > 0) {
                if (deleteArmed_ == serverRow_) {
                    servers_.erase(servers_.begin() + serverRow_);
                    writeServers();
                    serverRow_ = std::clamp(serverRow_, 0,
                                            std::max(0, static_cast<int>(servers_.size()) - 1));
                    deleteArmed_ = -1;
                    sound("DSPISTOL");
                } else {
                    deleteArmed_ = serverRow_;
                }
            } else if (down(cancel)) {
                deleteArmed_ = -1;
                screen_ = Screen::Player;
            }
        } else if (screen_ == Screen::QuickChat) {
            // QUICK CHAT: L/R the list (CO-OP, DEATHMATCH); Triangle
            // adds, Cross edits, Square deletes (pressed again).
            std::vector<std::string>& list = M_QuickChat(chatList_ == 1);
            const int count = static_cast<int>(list.size());
            const int before = chatRow_;
            if (down(platform::PadButton::LShoulder) || down(platform::PadButton::RShoulder)) {
                chatList_ = 1 - chatList_;
                chatRow_ = 0;
                deleteArmed_ = -1;
            } else {
                chatRow_ = std::clamp(chatRow_ + upDown, 0, std::max(0, count - 1));
                if (chatRow_ != before)
                    deleteArmed_ = -1;
                if (down(platform::PadButton::North)) {
                    deleteArmed_ = -1;
                    std::string message;
                    if (count < static_cast<int>(kQuickChatMessages) && editMessage(message)) {
                        list.push_back(message);
                        chatRow_ = static_cast<int>(list.size()) - 1;
                        M_SaveQuickChat();
                    }
                } else if (down(confirm) && count > 0) {
                    deleteArmed_ = -1;
                    std::string message = list[static_cast<std::size_t>(chatRow_)];
                    if (editMessage(message)) {
                        list[static_cast<std::size_t>(chatRow_)] = message;
                        M_SaveQuickChat();
                    }
                } else if (down(platform::PadButton::West) && count > 0) {
                    if (deleteArmed_ == chatRow_) {
                        list.erase(list.begin() + chatRow_);
                        M_SaveQuickChat();
                        chatRow_ =
                            std::clamp(chatRow_, 0, std::max(0, static_cast<int>(list.size()) - 1));
                        deleteArmed_ = -1;
                        sound("DSPISTOL");
                    } else {
                        deleteArmed_ = chatRow_;
                    }
                } else if (down(cancel)) {
                    deleteArmed_ = -1;
                    screen_ = fromHelp_ ? Screen::Help : Screen::Player;
                }
            }
        } else if (screen_ == Screen::Bindings) {
            // PRESET (row 0: every button at once), then each button.
            const int rows = platform::kPadButtonCount + 1;
            binding_ = std::clamp(binding_ + upDown, 0, rows - 1);
            const int turn = down(platform::PadButton::Right)  ? 1
                             : down(platform::PadButton::Left) ? -1
                                                               : 0;
            const int button = binding_ - 1;
            if (binding_ == 0 && turn) {
                const int count = static_cast<int>(presets().size());
                const int at = presetOf(M_Settings().pad_bindings);
                const int next = at < 0 ? (turn > 0 ? 0 : count - 1) : (at + turn + count) % count;
                const auto& keys = presets()[static_cast<std::size_t>(next)].keys;
                std::copy(keys.begin(), keys.end(), std::begin(M_EditSettings().pad_bindings));
                sound("DSSTNMOV");
            } else if (button >= 0 && button != kFixedButton && turn) {
                turnBinding(button, turn);
            }
            if (back) {
                M_SaveDefaults();
                screen_ = fromHelp_ ? Screen::Help : Screen::Options;
            }
        } else if (screen_ == Screen::GameDetails) {
            // A game's DETAILS: START plays it (Cross not: pressed twice
            // from the list, it would start the game), Square hosts
            // it (HOST A GAME: a network game, or offline with bots),
            // Triangle makes its CACHE (what is kept already and still
            // of these files skipped, what changed made again; never
            // cleared: the LIMIT lets the oldest go). (Cross prepared
            // the cache once: pressed twice from the list to play, it
            // prepared instead. Triangle is not BACK here.)
            // Up/down: LEVEL, SKILL and the cheats, left/right
            // changing them (for this game, played from here only).
            if (down(platform::PadButton::LShoulder) || down(platform::PadButton::RShoulder)) {
                detailsPage_ = 1 - detailsPage_;
                sound("DSPSTOP");
            }
            if (detailsPage_ == 1) {
                // LEVELS FINISHED: up/down, the skill shown.
                finishedSkill_ = std::clamp(finishedSkill_ + upDown, 0, kRecordSkills - 1);
            } else if (!entry().needs) {
                const std::vector<StartRow> rows = startRows();
                startRow_ = std::clamp(startRow_ + upDown, 0, static_cast<int>(rows.size()) - 1);
                const int turn = down(platform::PadButton::Right)  ? 1
                                 : down(platform::PadButton::Left) ? -1
                                                                   : 0;
                if (turn) {
                    changeStart(rows[static_cast<std::size_t>(startRow_)], turn);
                    startRow_ = std::min(startRow_, static_cast<int>(startRows().size()) - 1);
                    sound("DSSTNMOV");
                }
            }
            if (down(cancel)) {
                screen_ = Screen::List;
            } else if (down(platform::PadButton::Start) && !entry().needs) {
                netArgs_ = startArguments(entry());
                showStarting(entry());
                return entry();
            } else if (down(platform::PadButton::North) && !entry().needs && detailsPage_ == 0) {
                return prepare(&entry());
            } else if (down(platform::PadButton::West) && !entry().needs) {
                openMultiplayer(true);
                sound("DSPISTOL");
            }
        } else {
            if (upDown)
                step(upDown);
            // L/R: the tab. Left/right: the version, on a game with
            // several (elsewhere nothing).
            if (down(platform::PadButton::LShoulder))
                switchTab(-1);
            if (down(platform::PadButton::RShoulder))
                switchTab(+1);
            // (The game CURRENTLY PLAYING keeps its version: unmark it
            // first.)
            if (currentRow().versions.size() > 1 && !isPlaying(currentRow())) {
                if (down(platform::PadButton::Left))
                    switchVersion(-1);
                if (down(platform::PadButton::Right))
                    switchVersion(+1);
            }
            if (down(platform::PadButton::North))
                screen_ = Screen::Options;
            // Square: CURRENTLY PLAYING; the back button (Circle; Cross
            // where Circle confirms): ONLINE, to join a game or host one.
            if (down(platform::PadButton::West))
                togglePlaying();
            if (down(cancel))
                openMultiplayer(false);

            // Cross: its DETAILS; Start plays it; Select plays the game
            // marked CURRENTLY PLAYING, wherever the list is.
            if (down(confirm)) {
                openDetails();
            } else if (down(platform::PadButton::Start) && !entry().needs) {
                showStarting(entry());
                return entry();
            } else if (down(platform::PadButton::Select)) {
                if (const CatalogEntry* marked = markedEntry(); marked && !marked->needs) {
                    showStarting(*marked);
                    return *marked;
                }
            }
        }

        // Doom's menu sounds: a screen opening or closing, a move.
        const bool sideways =
            screen_ == Screen::List &&
            (down(platform::PadButton::LShoulder) || down(platform::PadButton::RShoulder) ||
             (currentRow().versions.size() > 1 &&
              (down(platform::PadButton::Left) || down(platform::PadButton::Right))));
        if (screen_ != before)
            sound(depth(screen_) < depth(before) ? "DSSWTCHX" : "DSSWTCHN");
        else if (upDown || sideways)
            sound("DSPSTOP");

        draw(nullptr);
        platform::video().present(screens[0]);
        AT_Frame();
        platform::system().sleepMicroseconds(15000);
    }
}

auto Launcher::nowMs() -> std::uint64_t
{
    return platform::system().microseconds() / 1000;
}

auto Launcher::showFrame() -> void
{
    draw(nullptr);
    platform::video().present(screens[0]);
    AT_Frame();
}

auto Launcher::setText(const char*& setting, const std::string& value) -> void
{
    setting = strdup(value.c_str()); // (kept, as the config's strings are)
}

auto Launcher::sound(const char* name) -> void
{
    if (!M_Settings().launcher_sounds || fallback_.empty())
        return;
    auto found = sounds_.find(name);
    if (found == sounds_.end())
        found = sounds_.emplace(name, WadReader(fallback_).read(name)).first;
    if (!found->second.empty())
        I_PlayLauncherSound(found->second.data(), found->second.size());
}

auto Launcher::depth(Screen screen) -> int
{
    switch (screen) {
    case Screen::List:
        return 0;
    case Screen::Options:
    case Screen::Multiplayer:
    case Screen::GameDetails:
        return 1;
    case Screen::BotEdit:
        return 3;
    default:
        return 2;
    }
}

auto Launcher::showStarting(const CatalogEntry& chosen) -> void
{
    M_WriteFile(choicePath().c_str(), chosen.key.data(), static_cast<int>(chosen.key.size()));
    sound("DSPISTOL");
    // Loading takes a few seconds with nothing else on screen.
    draw(&chosen);
    platform::video().present(screens[0]);
    AT_Frame();
}

auto Launcher::step(int direction) -> void
{
    Tab& t = tab();
    int i = t.selected;
    do {
        i += direction;
    } while (i >= 0 && i < static_cast<int>(t.rows.size()) &&
             !t.rows[static_cast<std::size_t>(i)].isGame());
    if (i >= 0 && i < static_cast<int>(t.rows.size()))
        t.selected = i;
}

auto Launcher::upperCase(std::string text) -> std::string
{
    for (char& c : text)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

auto Launcher::drawFooter(const Look& look, const Footer& f) -> void
{
    // The note, and what is at its right.
    int noteRoom = SCREENWIDTH - 2 * kFooterEdge;
    if (!f.noteRight.action.empty()) {
        const std::string right = button(f.noteRight.button) + " " + f.noteRight.action;
        const int width = textWidth(look, right);
        drawText(look, SCREENWIDTH - kFooterEdge - width, kFooterTop + 2, right, look.grey);
        noteRoom -= width + 12;
    }
    if (!f.note.empty())
        drawText(look, kFooterEdge, kFooterTop + 2, fit(look, f.note, noteRoom),
                 f.tone == Tone::Warn   ? nullptr
                 : f.tone == Tone::Gold ? look.gold
                                        : look.grey);
    // The buttons (render/v_buttons places them, as on every screen).
    for (const V_PlacedHint& p :
         V_PlaceHints(f.hints, f.instead, SCREENWIDTH,
                      [&look](const std::string& text) { return textWidth(look, text); })) {
        const std::string text = fit(look, p.text, p.room);
        drawText(look, p.x, kFooterTop + 14, text, p.instead ? look.gold : look.grey);
        if (p.off) {
            // Greyed out: the button and its word darkened.
            const std::uint8_t* dark = &look.colormap[22 * 256];
            const int right = std::min(SCREENWIDTH, p.x + textWidth(look, text));
            for (int y = kFooterTop + 13; y < std::min(SCREENHEIGHT, kFooterTop + 24); ++y)
                for (int x = std::max(0, p.x); x < right; ++x) {
                    std::uint8_t& px = screens[0][y * SCREENWIDTH + x];
                    px = dark[px];
                }
        }
    }
}

auto Launcher::drawPencil(const Look& look, int x, int y) -> int
{
    // . nothing, k dark (outline), y yellow (body), p pink (eraser),
    // w wood, g grey (tip).
    static const char* const kRows[] = {
        "......kkk",  ".....kpppk", "....kyyykk", "...kyyyk..", "..kyyyk...",
        ".kwyyk....", "kgwwk.....", "kgk.......", "kk........",
    };
    const auto& pal = look.playpal;
    if (pal.size() < 768)
        return 0;
    auto colour = [&pal](char c) -> int {
        switch (c) {
        case 'k':
            return nearest(pal, 20, 20, 20);
        case 'y':
            return nearest(pal, 240, 200, 40);
        case 'p':
            return nearest(pal, 230, 120, 140);
        case 'w':
            return nearest(pal, 220, 170, 110);
        case 'g':
            return nearest(pal, 120, 120, 120);
        default:
            return -1;
        }
    };
    int width = 0;
    for (int row = 0; row < 9; ++row) {
        const std::string line = kRows[row];
        width = std::max(width, static_cast<int>(line.size()));
        for (int col = 0; col < static_cast<int>(line.size()); ++col) {
            const int c = colour(line[static_cast<std::size_t>(col)]);
            const int px = x + col, py = y + row - 1;
            if (c >= 0 && px >= 0 && px < SCREENWIDTH && py >= 0 && py < SCREENHEIGHT)
                screens[0][py * SCREENWIDTH + px] = static_cast<std::uint8_t>(c);
        }
    }
    return width;
}

auto Launcher::draw(const CatalogEntry* loading) -> void
{
    const CatalogEntry& current = entry();
    const Look* look = &lookOf(current.iwad);
    if (!look->ok)
        look = &lookOf(fallback_);
    if (look != shown_) {
        I_SetPalette(look->playpal.data());
        shown_ = look;
    }
    drawBackground(*look);
    if (screen_ != Screen::List) {
        drawSettings(*look);
        return;
    }

    const std::string heading = "CHOOSE WHAT TO PLAY";
    drawText(*look, (SCREENWIDTH - textWidth(*look, heading)) / 2, 6, heading, look->gold);
    drawTabs(*look);

    // Keep the selection in view, with a row of context.
    Tab& t = tab();
    const int rows = static_cast<int>(t.rows.size());
    if (t.selected - 1 < t.top)
        t.top = std::max(0, t.selected - 1);
    if (t.selected + 1 >= t.top + kVisibleRows)
        t.top = t.selected + 2 - kVisibleRows;
    t.top = std::clamp(t.top, 0, std::max(0, rows - kVisibleRows));
    for (int r = 0; r < kVisibleRows && t.top + r < rows; ++r) {
        const int index = t.top + r;
        const Row& row = t.rows[static_cast<std::size_t>(index)];
        const int y = kListTop + r * kRowHeight;
        if (row.group) {
            drawText(*look, 12, y, row.group->title, look->gold);
            continue;
        }
        const bool isSelected = index == t.selected;
        const CatalogEntry& e = entryOf(row);
        const std::uint8_t* color = e.needs ? look->grey : isSelected ? look->white : nullptr;
        if (isSelected)
            drawText(*look, 18, y, ">", look->white);
        if (isPlaying(row))
            drawText(*look, 6, y, "*", look->gold); // CURRENTLY PLAYING
        int titleWidth = SCREENWIDTH - 36;
        if (row.versions.size() > 1) {
            // The version, at the right, between arrows (none on the
            // game CURRENTLY PLAYING: its version is fixed).
            const std::string version = isPlaying(row) ? e.version : "< " + e.version + " >";
            const int x = SCREENWIDTH - 12 - textWidth(*look, version);
            drawText(*look, x, y, version, isSelected ? look->white : look->grey);
            titleWidth = x - 8 - 28;
        }
        drawText(*look, 28, y, fit(*look, e.title, titleWidth), color);
    }
    if (t.top > 0)
        drawText(*look, SCREENWIDTH - 16, kListTop, "^", look->grey);
    if (t.top + kVisibleRows < rows)
        drawText(*look, SCREENWIDTH - 16, kListTop + (kVisibleRows - 1) * kRowHeight, "V",
                 look->grey);

    // The buttons, Square's CURRENTLY PLAYING among them (a game that
    // cannot play: what it needs, where PLAY would be); above them, at
    // the right, Select: the marked game played. (What a game holds,
    // its release: INFO's ABOUT, not here.)
    const bool plays = !current.needs;
    drawFooter(*look, {"",
                       Tone::Grey,
                       {{PadGlyph::Triangle, "OPTIONS"},
                        {PadGlyph::Square,
                         !plays                    ? ""
                         : current.key == playing_ ? "CLEAR"
                                                   : "MARK",
                         "CLEAR"},                   // (MARK or CLEAR: CLEAR's room either way)
                        {V_ConfirmButton(), "INFO"}, // (GAME DETAILS; short: all fit)
                        {V_BackButton(), "ONLINE"},
                        {PadGlyph::Start, plays ? "PLAY" : ""}},
                       plays ? "" : D_DescribeNeeds(current.needs),
                       {PadGlyph::Select, markedEntry() ? "PLAY MARKED" : ""}});

    if (loading) {
        // A dark band across the middle, the notice on it.
        const std::uint8_t* dark = &look->colormap[30 * 256];
        for (int y = 84; y < 116; ++y)
            for (int x = 0; x < SCREENWIDTH; ++x)
                screens[0][y * SCREENWIDTH + x] = dark[screens[0][y * SCREENWIDTH + x]];
        const std::string version = loading->version.empty() ? "" : " (" + loading->version + ")";
        const std::string text = fit(*look, "LOADING " + loading->title + version + "...", 300);
        drawText(*look, (SCREENWIDTH - textWidth(*look, text)) / 2, 96, text, look->white);
    }
}

} // namespace launcher

namespace {} // namespace

bool D_CatalogPlayable(const std::vector<CatalogGroup>& catalog)
{
    for (const CatalogGroup& g : catalog)
        for (const CatalogEntry& e : g.entries)
            if (!e.needs)
                return true;
    return false;
}

const CatalogEntry& D_RunLauncher(const std::vector<CatalogGroup>& catalog,
                                  std::vector<std::string>& netArgs)
{
    static std::unique_ptr<Launcher> launcher;
    launcher = std::make_unique<Launcher>(catalog);
    const CatalogEntry& chosen = launcher->run();
    I_StopLauncherAudio(); // (the game's music takes over)
    netArgs = launcher->netArgs();
    return chosen;
}

} // namespace engine
