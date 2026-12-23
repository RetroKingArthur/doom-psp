// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: see launcher.h.
//
// Nothing of the game is loaded yet, so it reads what it shows straight
// from the WAD files: the palette, the dimming colour map, the title
// picture and the menu font of the selected entry's game.
//
#include "core/m_memory.h"
#include "launcher/launcher.h"
#include "core/per_game.h"
#include "ui/m_bindings.h"
#include "launcher/choice.h"
#include "launcher/launcher_class.h"
#include "ui/v_popup.h"
#include "launcher/loader.h"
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
#include "launcher/install/installation.h"
#include "platform/Platform.h"
#include "render/r_renderer.h"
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
#include <set>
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

Launcher::Launcher(const Catalog& catalog) : catalog_(catalog)
{
    takeCatalog();
}

// The list, from catalog_: as the launcher starts, and again when mods came
// or went while it runs.
auto Launcher::takeCatalog() -> void
{
    tabs_.clear();
    allRows_.clear();
    plain_.clear();
    playingRow_ = -1;
    fingerprints_.clear();
    variants_.clear();
    variantsKnown_ = false;
    joinable_.clear();
    placeMyGames();
    Tab all{"ALL", {}};
    for (const CatalogGroup& g : catalog_.groups) {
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
    // Each game as listed, without mods; then with those on for it.
    for (const CatalogGroup& g : catalog_.groups)
        for (const CatalogEntry& e : g.entries)
            plain_.emplace(e.key, e);
    modChoices_.load();
    // (A key from when packs and mods were games: the game they are on
    // now, kept so.)
    const std::string marked = keyIn(playingPath());
    playing_ = movedKey(marked);
    if (playing_ != marked)
        M_WriteFile(playingPath().c_str(), playing_.data(), static_cast<int>(playing_.size()));
    const std::string chosen = rememberedKey();
    const std::string remembered = movedKey(chosen);
    if (remembered != chosen)
        M_WriteFile(choicePath().c_str(), remembered.data(), static_cast<int>(remembered.size()));
    for (const auto& game : plain_)
        applyChoices(game.first);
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
    const std::string key = playingRow_ >= 0 ? playing_ : remembered;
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

// Files came or went in WADS/ (GET MODS, ADD MODS): looked at again, what was
// learnt kept for the next start (catalog.cache, scan.cache), and said on the
// list.
auto Launcher::refreshCatalog() -> void
{
    if (!filesChanged_)
        return;
    filesChanged_ = false;
    status_ = "LOOKING AT YOUR MODS...";
    showFrame();
    const std::string chosen = entry().key;
    const Catalog before = std::move(catalog_);
    catalog_ = D_BuildCatalog([](int /*done*/, int /*total*/) {});
    const CatalogCacheUse use = D_CatalogCacheUse();
    I_Printf("launcher: files changed: %d WADs, %d read\n", use.wads, use.read);
    D_ForgetFingerprints(); // (a file replaced: another one)
    takeCatalog();
    wads_ = WadScan();
    scanWads();
    // (The game that was chosen stays so.)
    for (Tab& t : tabs_)
        for (int i = 0; i < static_cast<int>(t.rows.size()); ++i)
            for (const CatalogEntry* e : t.rows[static_cast<std::size_t>(i)].versions)
                if (e->key == chosen)
                    t.selected = i;
    if (const std::string news = D_CatalogNews(before, catalog_); !news.empty()) {
        news_ = news;
        I_Printf("launcher: new: %s\n", news.c_str());
    }
    status_.clear();
}

auto Launcher::run() -> const CatalogEntry&
{
    const MemScope owner(MemOwner::Launcher);
    I_InitGraphics();
    // CACHE ALL GAMES: the next game waiting, its cache made at once,
    // before the launcher's sound and the WADs' scan (a cache run needs
    // neither, and they would be the most of it).
    for (std::string key = DC_NextPrepare(); !key.empty(); key = DC_NextPrepare())
        if (const CatalogEntry* next = findEntry(key); next && !next->needs)
            return prepare(next, false);
    // Sound from the start (SETTINGS: MUSIC, SOUNDS); left running for
    // the game.
    L_Loader().tick();
    I_StartLauncherAudio();
    L_Loader().tick();
    playMusic();
    // Every WAD checked once, as the launcher starts (scan.cache: what is
    // unchanged is not read again): songs, fonts and the games'
    // fingerprints, which ONLINE and hosting then take as they are.
    scanWads();
    L_Loader().finish(); // (the launcher's first frame next)
    const bool crossConfirms = platform::input().confirmButton() == platform::ConfirmButton::South;
    const auto confirm = crossConfirms ? platform::PadButton::South : platform::PadButton::East;
    const auto cancel = crossConfirms ? platform::PadButton::East : platform::PadButton::South;
    std::uint32_t previous = ~0u; // nothing counts as pressed until released once
    int held = 0;
    // A newer version: what was heard last; looked for again (AUTO CHECK,
    // once a day) in the background.
    updater_.load();
    updater_.startQuiet();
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
        const std::uint32_t buttons = padButtons();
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

        const Input in{pressed, confirm, cancel, upDown, back};
        const CatalogEntry* chosen = nullptr;
        switch (screen_) {
        case Screen::Multiplayer:
            chosen = handleMultiplayer(in);
            break;
        case Screen::Found:
            chosen = handleFound(in);
            break;
        case Screen::Options:
            chosen = handleOptions(in);
            break;
        case Screen::Help:
            chosen = handleHelp(in);
            break;
        case Screen::Gallery:
            chosen = handleGallery(in);
            break;
        case Screen::Cache:
            chosen = handleCache(in);
            break;
        case Screen::Update:
            chosen = handleUpdate(in);
            break;
        case Screen::GetMods:
            chosen = handleGetMods(in);
            break;
        case Screen::Settings:
            chosen = handleSettings(in);
            break;
        case Screen::Player:
            chosen = handlePlayer(in);
            break;
        case Screen::Customize:
            chosen = handleCustomize(in);
            break;
        case Screen::BotEdit:
            chosen = handleBotEdit(in);
            break;
        case Screen::MyGames:
            chosen = handleMyGames(in);
            break;
        case Screen::MyGameEdit:
            chosen = handleMyGameEdit(in);
            break;
        case Screen::MyGamePick:
            chosen = handleMyGamePick(in);
            break;
        case Screen::Wifi:
            chosen = handleWifi(in);
            break;
        case Screen::Servers:
            chosen = handleServers(in);
            break;
        case Screen::QuickChat:
            chosen = handleQuickChat(in);
            break;
        case Screen::Bindings:
            chosen = handleBindings(in);
            break;
        case Screen::GameDetails:
            chosen = handleGameDetails(in);
            break;
        default: // the list
            chosen = handleList(in);
            break;
        }
        if (chosen) {
            platform::system().keepAwake(true); // (the game loads next)
            return *chosen;
        }
        if (before == Screen::List && screen_ != Screen::List)
            news_.clear(); // (seen)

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

        updater_.tick(wifiWanted());
        draw();
        // A screenshot saved (the console's button): said over the bottom
        // line for a moment. (Taken from the frame before: not in it.)
        if (std::string news = platform::video().screenshotNews(); !news.empty()) {
            shotNote_ = news;
            shotUntil_ = nowMs() + 2500;
            galleryNews();
            sound(news.compare(0, 10, "SCREENSHOT") == 0 ? "DSITEMUP" : "DSOOF");
        }
        if (nowMs() < shotUntil_ && shown_ && !platform::video().screenshotWanted()) {
            for (int y = kFooterTop; y < kFooterTop + 11; ++y)
                std::memset(screens[0] + y * SCREENPITCH, 0, static_cast<std::size_t>(SCREENWIDTH));
            drawText(*shown_, kFooterEdge, kFooterTop + 2, shotNote_, shown_->gold);
        }
        platform::video().present(screens[0]);
        AT_Frame();
        platform::system().keepAwake(false); // (its screens: the player acts)
        platform::system().sleepMicroseconds(15000);
    }
}

auto Launcher::padButtons() -> std::uint32_t
{
    using platform::PadButton;
    const platform::PadState pad = platform::input().poll();
    std::uint32_t buttons = pad.buttons;
    if (pad.stickY < -0.5f)
        buttons |= static_cast<std::uint32_t>(PadButton::Up);
    if (pad.stickY > 0.5f)
        buttons |= static_cast<std::uint32_t>(PadButton::Down);
    if (pad.stickX < -0.5f)
        buttons |= static_cast<std::uint32_t>(PadButton::Left);
    if (pad.stickX > 0.5f)
        buttons |= static_cast<std::uint32_t>(PadButton::Right);
    return buttons;
}

auto Launcher::nowMs() -> std::uint64_t
{
    return platform::system().microseconds() / 1000;
}

auto Launcher::showFrame() -> void
{
    draw();
    platform::video().present(screens[0]);
    AT_Frame();
}

auto Launcher::setText(const char*& setting, const std::string& value) -> void
{
    setting = strdup(value.c_str()); // (kept, as the config's strings are)
}

auto Launcher::loadSounds(std::initializer_list<const char*> names) -> void
{
    if (!M_Settings().launcher_sounds || fallback_.empty())
        return;
    std::unique_ptr<WadReader> wad; // (opened once, if any is missing)
    for (const char* name : names)
        if (sounds_.count(name) == 0) {
            if (!wad)
                wad = std::make_unique<WadReader>(fallback_);
            sounds_.emplace(name, wad->read(name));
        }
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
    case Screen::MyGameEdit:
        return 3;
    case Screen::MyGamePick:
        return 4;
    default:
        return 2;
    }
}

auto Launcher::showStarting(const CatalogEntry& chosen) -> void
{
    M_WriteFile(choicePath().c_str(), chosen.key.data(), static_cast<int>(chosen.key.size()));
    sound("DSPISTOL");
    // The list stays on screen while the game loads (its wheel, I_Busy,
    // over it).
    draw();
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
    V_DrawFooter(f, fontOn(look));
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
                screens[0][py * SCREENPITCH + px] = static_cast<std::uint8_t>(c);
        }
    }
    return width;
}

auto Launcher::draw() -> void
{
    const Look* look = &shownLook();
    if (look != shown_) {
        I_SetPalette(look->playpal.data());
        shown_ = look;
    }
    drawBackground(*look);
    if (screen_ != Screen::List) {
        drawSettings(*look);
        return;
    }
    const CatalogEntry& current = entry();

    drawTabs(*look);

    // Keep the selection in view, with a row of context.
    Tab& t = tab();
    const int rows = static_cast<int>(t.rows.size());
    if (t.selected - 1 < t.top)
        t.top = std::max(0, t.selected - 1);
    if (t.selected + 1 >= t.top + kGameRows)
        t.top = t.selected + 2 - kGameRows;
    t.top = std::clamp(t.top, 0, std::max(0, rows - kGameRows));
    // (In line with the L and R above and the buttons below.)
    constexpr int kLeft = kHintEdge, kTitle = kLeft + 20;
    const int kRight = SCREENWIDTH - kHintEdge;
    for (int r = 0; r < kGameRows && t.top + r < rows; ++r) {
        const int index = t.top + r;
        const Row& row = t.rows[static_cast<std::size_t>(index)];
        const int y = kGamesTop + r * kRowHeight;
        if (row.group) {
            drawText(*look, kLeft, y, row.group->title, look->gold);
            continue;
        }
        const bool isSelected = index == t.selected;
        const CatalogEntry& e = entryOf(row);
        const std::uint8_t* color = e.needs ? look->grey : isSelected ? look->white : nullptr;
        if (isSelected)
            drawText(*look, kLeft + 10, y, ">", look->white);
        if (isPlaying(row))
            drawText(*look, kLeft, y, "*", look->gold); // CURRENTLY PLAYING
        int titleWidth = kRight - kTitle;
        if (row.versions.size() > 1) {
            // The version, at the right, between arrows (none on the
            // game CURRENTLY PLAYING: its version is fixed).
            const std::string version = isPlaying(row) ? e.version : "< " + e.version + " >";
            const int x = kRight - textWidth(*look, version);
            drawText(*look, x, y, version, isSelected ? look->white : look->grey);
            titleWidth = x - 8 - kTitle;
        }
        // After the title: its level pack, + MODS if mods are on (MAPS and
        // MODS, in its GAME DETAILS); a player's game (MY GAMES): its name
        // alone.
        const std::string mark = e.named
                                     ? ""
                                     : (e.levelPack.key.empty() ? "" : " + " + e.levelPack.title) +
                                           (e.mods.empty() ? "" : " + MODS");
        const std::string title =
            fit(*look, e.title, titleWidth - (mark.empty() ? 0 : textWidth(*look, mark)));
        drawText(*look, kTitle, y, title, color);
        if (!mark.empty())
            drawText(*look, kTitle + textWidth(*look, title), y, mark, look->gold);
    }
    if (t.top > 0)
        drawText(*look, kRight - 8, kGamesTop, "^", look->grey);
    if (t.top + kGameRows < rows)
        drawText(*look, kRight - 8, kGamesTop + (kGameRows - 1) * kRowHeight, "V", look->grey);

    // The buttons, Square's CURRENTLY PLAYING among them (a game that
    // cannot play: what it needs, where PLAY would be); above them, at
    // the right, Select: UPDATE, a newer version known. (What a game
    // holds, its release: INFO's ABOUT, not here.)
    const bool plays = !current.needs;
    drawFooter(*look, {news_,
                       Tone::Gold,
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
                       {PadGlyph::Select, updateOffered() ? "UPDATE" : ""},
                       // (This build's version: the VERSION file's, as it was built;
                       // and a newer one heard of, in gold beside it.)
                       "V" DOOM_PSP_VERSION,
                       updater_.ready()   ? "RESTART FOR " + updater_.installed()
                       : updater_.newer() ? "UPDATE " + updater_.latest().tag
                                          : ""});
    // SELECT's question: UPDATE TO X.Y.Z?
    if (updateAsked_) {
        V_Popup popup;
        popup.title = "UPDATE TO " + updater_.latest().tag + "?";
        popup.about = "V" + VersionText(Updater::current()) + " STAYS, AS DOOM (PREVIOUS)";
        SettingRow size{"DOWNLOAD", megabytes(updater_.latest().zipSize),
                        "FROM THE GAME'S RELEASES ON GITHUB"};
        size.fixed = true;
        popup.rows = {size};
        popup.hints = {{V_ConfirmButton(), "UPDATE"}, {V_BackButton(), "LATER"}};
        V_DrawPopup(popup, fontOn(*look));
    }
}

} // namespace launcher

bool D_CatalogPlayable(const Catalog& catalog)
{
    for (const CatalogGroup& g : catalog.groups)
        for (const CatalogEntry& e : g.entries)
            if (!e.needs)
                return true;
    return false;
}

CatalogEntry D_RunLauncher(const Catalog& catalog, std::vector<std::string>& netArgs)
{
    L_Loader().tick();
    auto launcher = std::make_unique<Launcher>(catalog);
    CatalogEntry chosen = launcher->run();
    I_StopLauncherAudio(); // (the game's music takes over)
    netArgs = launcher->netArgs();
    // Nothing of it stays while the game plays.
    launcher.reset();
    closeLooks();
    return chosen;
}

std::string D_CatalogNews(const Catalog& before, const Catalog& now)
{
    std::set<std::string> known;
    for (const CatalogGroup& g : before.groups)
        for (const CatalogEntry& e : g.entries)
            known.insert(e.key);
    for (const CatalogMaps& m : before.maps)
        known.insert(m.key);
    for (const CatalogMod& m : before.mods)
        known.insert(m.key);
    int games = 0, packs = 0, mods = 0;
    std::string title;
    const auto count = [&](const std::string& key, const std::string& name, int& kind) {
        if (known.count(key))
            return;
        ++kind;
        title = name;
    };
    for (const CatalogGroup& g : now.groups)
        for (const CatalogEntry& e : g.entries)
            count(e.key, e.title, games);
    for (const CatalogMaps& m : now.maps)
        count(m.key, m.title, packs);
    for (const CatalogMod& m : now.mods)
        count(m.key, m.title, mods);
    if (games + packs + mods == 0)
        return {};
    if (games + packs + mods == 1)
        return "NEW: " + title + (packs ? " (INFO: MAPS)" : mods ? " (INFO: MODS)" : "");
    std::string text;
    const auto say = [&text](int n, const char* one, const char* more) {
        if (n)
            text += (text.empty() ? "NEW: " : ", ") + std::to_string(n) + (n == 1 ? one : more);
    };
    say(games, " GAME", " GAMES");
    say(packs, " LEVEL PACK", " LEVEL PACKS");
    say(mods, " MOD", " MODS");
    return text + (packs + mods ? " (A GAME'S INFO)" : "");
}

} // namespace engine
