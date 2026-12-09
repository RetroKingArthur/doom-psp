// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: see d_launcher.h.
//
// Nothing of the game is loaded yet, so it reads what it shows straight
// from the WAD files: the palette, the dimming colour map, the title
// picture and the menu font of the selected entry's game.
//
#include "game/d_launcher.h"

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

namespace {

// kDefaultIcons: four marines (the players' colours) and the three
// starting bots' (tools/icon_art.py), put in icons/ when not there.
#include "game/d_default_icons.inc"

constexpr char kChoiceFile[] = "launch.txt";
// The game marked CURRENTLY PLAYING (Square in the list): the launcher
// opens on it.
constexpr char kPlayingFile[] = "playing.txt";

std::string choicePath()
{
    return platform::fileSystem().saveDirectory() + kChoiceFile;
}

std::string playingPath()
{
    return platform::fileSystem().saveDirectory() + kPlayingFile;
}

// The key in a file of the save directory (empty: none).
std::string keyIn(const std::string& path)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return {};
    std::string text(static_cast<std::size_t>(std::min<std::int64_t>(file->size(), 512)), '\0');
    if (!file->readExact(text.data(), text.size()))
        return {};
    while (!text.empty() && static_cast<unsigned char>(text.back()) <= ' ')
        text.pop_back();
    return text;
}

std::string rememberedKey()
{
    return keyIn(choicePath());
}

// ---------------------------------------------------------------------------
// Reading lumps from a WAD file
// ---------------------------------------------------------------------------

class WadReader
{
public:
    explicit WadReader(const std::string& path)
    {
        file_ = platform::fileSystem().open(path, platform::File::Mode::Read);
        unsigned char header[12];
        if (!file_ || !file_->readExact(header, sizeof(header)))
            return;
        const std::uint32_t count = le32(header + 4);
        if (count > 65536 || !file_->seek(le32(header + 8)))
            return;
        directory_.resize(static_cast<std::size_t>(count) * 16);
        if (!file_->readExact(directory_.data(), directory_.size()))
            directory_.clear();
    }

    // What tells this file from another without reading it: its size and
    // header (lump count, directory offset); "" if it cannot be read.
    static std::string identity(const std::string& path)
    {
        auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
        unsigned char header[12];
        if (!file || !file->readExact(header, sizeof(header)))
            return {};
        return std::to_string(file->size()) + ":" + std::to_string(le32(header + 4)) + ":" +
               std::to_string(le32(header + 8));
    }

    // Its songs (D_...) as one number: their names and sizes (the same
    // songs in two WADs, the same number); 0 if none.
    std::uint32_t musicHash() const
    {
        std::uint32_t h = 2166136261u;
        bool any = false;
        for (std::size_t i = 0; i < directory_.size() / 16; ++i) {
            const unsigned char* d = &directory_[i * 16];
            if (strncasecmp(reinterpret_cast<const char*>(d + 8), "D_", 2) != 0)
                continue;
            any = true;
            for (int b = 4; b < 16; ++b) // size, name
                h = (h ^ static_cast<unsigned char>(std::toupper(d[b]))) * 16777619u;
        }
        return any ? h : 0;
    }

    // Its font (STCFN033...) as one number: the letters themselves; 0 if
    // it has none.
    std::uint32_t fontHash()
    {
        std::uint32_t h = 2166136261u;
        bool any = false;
        for (int c = 0; c < 64; ++c) {
            char name[9];
            std::snprintf(name, sizeof(name), "STCFN%.3d", c + 33);
            for (std::uint8_t byte : read(name)) {
                any = true;
                h = (h ^ byte) * 16777619u;
            }
            h = (h ^ static_cast<unsigned>(c)) * 16777619u;
        }
        return any ? h : 0;
    }

    // The names of its lumps starting with `prefix` (upper case), each once,
    // in the WAD's order.
    std::vector<std::string> names(const char* prefix) const
    {
        std::vector<std::string> found;
        const std::size_t n = std::strlen(prefix);
        for (std::size_t i = 0; i < directory_.size() / 16; ++i) {
            const char* raw = reinterpret_cast<const char*>(&directory_[i * 16 + 8]);
            std::string name(raw, strnlen(raw, 8));
            for (char& c : name)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (name.compare(0, n, prefix) == 0 &&
                std::find(found.begin(), found.end(), name) == found.end())
                found.push_back(name);
        }
        return found;
    }

    // The last lump of that name (as W_GetNumForName finds it), or empty.
    std::vector<std::uint8_t> read(const char* name)
    {
        for (std::size_t i = directory_.size() / 16; i-- > 0;) {
            const unsigned char* d = &directory_[i * 16];
            if (strncasecmp(reinterpret_cast<const char*>(d + 8), name, 8) != 0)
                continue;
            std::vector<std::uint8_t> data(le32(d + 4));
            if (!file_->seek(le32(d)) || !file_->readExact(data.data(), data.size()))
                return {};
            return data;
        }
        return {};
    }

private:
    static std::uint32_t le32(const unsigned char* p)
    {
        return p[0] | p[1] << 8 | p[2] << 16 | static_cast<std::uint32_t>(p[3]) << 24;
    }

    std::unique_ptr<platform::File> file_;
    std::vector<unsigned char> directory_;
};

// ---------------------------------------------------------------------------
// A game's look: palette, colour map, title picture, font
// ---------------------------------------------------------------------------

struct Look
{
    std::vector<std::uint8_t> playpal;  // 768 bytes (the first palette)
    std::vector<std::uint8_t> colormap; // 34 x 256
    std::vector<std::uint8_t> picture;  // TITLEPIC (or INTERPIC): a patch, or raw 320x200
    std::vector<std::uint8_t> font[64]; // STCFN033..STCFN096 ('!'..'`')
    // Font colour translations, made from this palette.
    std::uint8_t white[256], gold[256], grey[256];
    std::uint8_t whiteIndex = 0; // the palette's whitest colour (the current tab's underline)
    bool ok = false;
};

int nearest(const std::vector<std::uint8_t>& pal, int r, int g, int b)
{
    int best = 0;
    int bestDist = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = pal[i * 3] - r, dg = pal[i * 3 + 1] - g, db = pal[i * 3 + 2] - b;
        const int dist = dr * dr + dg * dg + db * db;
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

// Each colour to its brightness in the given hue.
void tint(const std::vector<std::uint8_t>& pal, std::uint8_t* table, int r, int g, int b)
{
    for (int i = 0; i < 256; ++i) {
        const int lum = std::max({pal[i * 3], pal[i * 3 + 1], pal[i * 3 + 2]});
        table[i] =
            static_cast<std::uint8_t>(nearest(pal, r * lum / 255, g * lum / 255, b * lum / 255));
    }
}

const Look& lookOf(const std::string& iwad)
{
    static std::map<std::string, std::unique_ptr<Look>> cache;
    auto& slot = cache[iwad];
    if (slot)
        return *slot;
    slot = std::make_unique<Look>();
    Look& look = *slot;
    if (iwad.empty())
        return look;
    WadReader wad(iwad);
    look.playpal = wad.read("PLAYPAL");
    look.colormap = wad.read("COLORMAP");
    look.picture = wad.read("TITLEPIC");
    if (look.picture.empty())
        look.picture = wad.read("INTERPIC"); // the BFG Edition's Doom has no TITLEPIC
    for (int c = 0; c < 64; ++c) {
        char name[9];
        std::snprintf(name, sizeof(name), "STCFN%.3d", c + 33);
        look.font[c] = wad.read(name);
    }
    look.ok = look.playpal.size() >= 768 && look.colormap.size() >= 34 * 256;
    if (look.ok) {
        tint(look.playpal, look.white, 255, 255, 255);
        tint(look.playpal, look.gold, 255, 200, 60);
        tint(look.playpal, look.grey, 150, 150, 150);
        look.whiteIndex = static_cast<std::uint8_t>(nearest(look.playpal, 255, 255, 255));
    }
    return look;
}

// ---------------------------------------------------------------------------
// Drawing into screens[0]
// ---------------------------------------------------------------------------

std::int16_t s16(const std::uint8_t* p)
{
    return static_cast<std::int16_t>(p[0] | p[1] << 8);
}

// Draws a patch (column posts), clipped to the screen. False if the data
// is not a patch.
bool drawPatch(const std::vector<std::uint8_t>& patch, int x, int y, const std::uint8_t* translate)
{
    if (patch.size() < 8)
        return false;
    const int width = s16(&patch[0]);
    const int height = s16(&patch[2]);
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024 ||
        patch.size() < 8 + static_cast<std::size_t>(width) * 4)
        return false;
    x -= s16(&patch[4]);
    y -= s16(&patch[6]);
    byte* const screen = screens[0];
    for (int col = 0; col < width; ++col) {
        const int sx = x + col;
        std::uint32_t ofs = patch[8 + col * 4] | patch[9 + col * 4] << 8 |
                            patch[10 + col * 4] << 16 |
                            static_cast<std::uint32_t>(patch[11 + col * 4]) << 24;
        while (ofs + 2 < patch.size() && patch[ofs] != 0xff) {
            const int top = patch[ofs];
            const int length = patch[ofs + 1];
            if (ofs + 3 + length > patch.size())
                break;
            const std::uint8_t* src = &patch[ofs + 3];
            if (sx >= 0 && sx < SCREENWIDTH) {
                for (int i = 0; i < length; ++i) {
                    const int sy = y + top + i;
                    if (sy >= 0 && sy < SCREENHEIGHT)
                        screen[sy * SCREENWIDTH + sx] = translate ? translate[src[i]] : src[i];
                }
            }
            ofs += 4 + length;
        }
    }
    return true;
}

// The launcher's font: one game's, whatever game's look is shown (the
// letters would change shape between id's games and Freedoom); null until
// chosen (Launcher), and then a look's own.
const Look* g_fontLook = nullptr;

// Character c's glyph (33 + c), or null if there is none.
const std::vector<std::uint8_t>* glyph(const Look& look, int c)
{
    if (c < 0 || c >= 64)
        return nullptr;
    const Look& from = g_fontLook && g_fontLook->font[c].size() >= 8 ? *g_fontLook : look;
    return from.font[c].size() >= 8 ? &from.font[c] : nullptr;
}

int textWidth(const Look& look, const std::string& text)
{
    int w = 0;
    for (char ch : text) {
        if (V_IsButtonChar(ch)) {
            w += V_ButtonAdvance(ch);
            continue;
        }
        const auto* g = glyph(look, std::toupper(static_cast<unsigned char>(ch)) - 33);
        w += g ? s16(g->data()) : 4;
    }
    return w;
}

// Cut to fit `width` pixels, with "..." when shortened.
std::string fit(const Look& look, std::string text, int width)
{
    if (textWidth(look, text) <= width)
        return text;
    while (!text.empty() && textWidth(look, text + "...") > width)
        text.pop_back();
    return text + "...";
}

// A pad button, as text (v_buttons.h).
std::string button(PadGlyph g)
{
    return {V_ButtonChar(g)}; // (one character)
}

// The text, with the pad's buttons where it names them (v_buttons.h).
void drawText(const Look& look, int x, int y, const std::string& text, const std::uint8_t* color)
{
    for (char ch : text) {
        if (V_IsButtonChar(ch)) {
            V_DrawButton(x, y, ch, look.playpal.data());
            x += V_ButtonAdvance(ch);
            continue;
        }
        const auto* g = glyph(look, std::toupper(static_cast<unsigned char>(ch)) - 33);
        if (!g) {
            x += 4;
            continue;
        }
        drawPatch(*g, x, y, color);
        x += s16(g->data());
    }
}

constexpr int kRowHeight = 10;
constexpr int kFooterTop = 172;
// The bottom lines' margins, left and right: the same on every screen (the
// game list's full line needs them this narrow).
constexpr int kFooterEdge = kHintEdge;
static_assert(kFooterTop + 2 == kHintNoteY && kFooterTop + 14 == kHintLineY,
              "the launcher's bottom lines where every screen's are");

void drawBackground(const Look& look)
{
    byte* const screen = screens[0];
    std::memset(screen, 0, SCREENWIDTH * SCREENHEIGHT);
    if (look.picture.size() == ORIGWIDTH * SCREENHEIGHT) {
        // A raw classic screen, centred (black beside it in widescreen).
        for (int y = 0; y < SCREENHEIGHT; ++y)
            std::memcpy(screen + y * SCREENWIDTH + WIDESCREENDELTA, &look.picture[y * ORIGWIDTH],
                        ORIGWIDTH);
    } else if (look.picture.size() >= 8) {
        // A patch, centred: of a widescreen one (2024 re-release), the middle.
        drawPatch(look.picture, (SCREENWIDTH - s16(&look.picture[0])) / 2, 0, nullptr);
    }
    // Dimmed evenly, so the text reads over it (colour map rows: 0 full
    // brightness, 31 darkest).
    const std::uint8_t* dim = &look.colormap[25 * 256];
    for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i)
        screen[i] = dim[screen[i]];
}

// ---------------------------------------------------------------------------
// The list
// ---------------------------------------------------------------------------

// The games in tabs: ALL (every game, under its group's heading, as one
// list), then one a group (DOOM, DOOM II, FINAL DOOM, ...). Left and right
// (or L and R) switch tabs, up and down choose in the tab's list.
struct Row
{
    const CatalogGroup* group = nullptr; // a heading (in ALL)
    // A game, or its versions (the same game from several releases, one
    // row: left/right choose the version).
    std::vector<const CatalogEntry*> versions;
    bool isGame() const { return !versions.empty(); }
};

struct Tab
{
    std::string title;
    std::vector<Row> rows;
    int selected = 0; // the chosen row
    int top = 0;      // the first row shown
};

// What a button can do in play: the key it sends (the game's own keys, as
// default.cfg has them).
struct Action
{
    const char* name;
    int key;
};

std::vector<Action> actions()
{
    const Settings& s = M_Settings();
    return {{"MOVE FORWARD", s.key_up},
            {"MOVE BACK", s.key_down},
            {"TURN LEFT", s.key_left},
            {"TURN RIGHT", s.key_right},
            {"STRAFE LEFT", s.key_strafeleft},
            {"STRAFE RIGHT", s.key_straferight},
            {"FIRE", s.key_fire},
            {"USE", s.key_use},
            {"RUN", s.key_speed},
            {"STRAFE (HOLD)", s.key_strafe},
            {"NEXT WEAPON", KEY_WEAPNEXT},
            {"PREVIOUS WEAPON", KEY_WEAPPREV},
            {"AUTOMAP", KEY_TAB},
            {"MENU", KEY_ESCAPE},
            {"NOTHING", 0}};
}

// The PSP's buttons, in PadButton order. Start stays the menu: the game's
// menu can always be reached.
constexpr const char* kButtonNames[platform::kPadButtonCount] = {
    "UP",     "DOWN",     "LEFT", "RIGHT", "CROSS", "CIRCLE",
    "SQUARE", "TRIANGLE", "L",    "R",     "START", "SELECT"};
constexpr int kFixedButton = 10; // Start

// KEY BINDINGS' presets: every button's key at once. CLASSIC is the
// defaults; SHOOTER fires and uses on the shoulders, as the PSP's shooters
// do, strafing on Square and Circle.
struct Preset
{
    const char* name;
    const char* about;
    std::array<int, platform::kPadButtonCount> keys;
};
const std::vector<Preset>& presets()
{
    static const std::vector<Preset> kPresets = [] {
        const Settings defaults;
        Preset classic{"CLASSIC", "SQUARE FIRES, CROSS USES, L AND R STRAFE", {}};
        std::copy(std::begin(defaults.pad_bindings), std::end(defaults.pad_bindings),
                  classic.keys.begin());
        // Up, Down, Left, Right, Cross, Circle, Square, Triangle, L, R, Start, Select
        const Preset shooter{"SHOOTER",
                             "R FIRES, L USES, SQUARE AND CIRCLE STRAFE",
                             {KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW,
                              KEY_WEAPPREV, '.', ',', KEY_WEAPNEXT, ' ', KEY_RCTRL, KEY_ESCAPE,
                              KEY_TAB}};
        return std::vector<Preset>{classic, shooter};
    }();
    return kPresets;
}
// The preset the bindings are (-1: CUSTOM, your own).
int presetOf(const int (&bindings)[platform::kPadButtonCount])
{
    const std::vector<Preset>& list = presets();
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (std::equal(std::begin(bindings), std::end(bindings),
                       list[static_cast<std::size_t>(i)].keys.begin()))
            return i;
    return -1;
}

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
        Cache,       // OPTIONS: CACHE (its size, its limit, every game's)
    };
    // GAME DETAILS' rows choosing how PLAY starts the game.
    enum StartRow
    {
        kStartLevel,
        kStartSkill,
        kStartGod,
        kStartArsenal,
        kStartAmmo,
        kStartNoclip,
    };
    static constexpr const char* kStartLabels[] = {"LEVEL",       "SKILL",         "GOD MODE",
                                                   "ALL WEAPONS", "INFINITE AMMO", "NO CLIPPING"};
    // A saved server (SERVERS): what you call it, where it is.
    struct Server
    {
        std::string name;
        std::string address; // host[:port]
    };
    // A bot made (CUSTOMIZATION: BOTS): what it is called, how well it
    // plays, its picture.
    struct BotProfile
    {
        std::string name;
        int skill = 2;    // 0 EASY .. 4 NIGHTMARE
        std::string icon; // a PNG under the data directory (icons/...); empty: its colour's head
    };
    // A WAD you have with songs (the launcher's music).
    struct MusicWad
    {
        std::string path;               // under the data directory (the setting)
        std::vector<std::string> songs; // lump names, D_...
    };

public:
    explicit Launcher(const std::vector<CatalogGroup>& catalog)
    {
        installDefaultIcons();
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

    const CatalogEntry& run()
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
        const bool crossConfirms =
            platform::input().confirmButton() == platform::ConfirmButton::South;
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
                (down(platform::PadButton::Down) || (repeat && holding(platform::PadButton::Down)))
                    ? 1
                : (down(platform::PadButton::Up) || (repeat && holding(platform::PadButton::Up)))
                    ? -1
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
                            const auto known = std::find_if(
                                servers_.begin(), servers_.end(),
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
                            if (!e->needs &&
                                std::find(keys.begin(), keys.end(), e->key) == keys.end())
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
                            chatRow_ = std::clamp(chatRow_, 0,
                                                  std::max(0, static_cast<int>(list.size()) - 1));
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
                    const int next =
                        at < 0 ? (turn > 0 ? 0 : count - 1) : (at + turn + count) % count;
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
                    startRow_ =
                        std::clamp(startRow_ + upDown, 0, static_cast<int>(rows.size()) - 1);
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
                } else if (down(platform::PadButton::North) && !entry().needs &&
                           detailsPage_ == 0) {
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

private:
    static constexpr int kTabsTop = 21;
    static constexpr int kTabGap = 12;
    static constexpr int kListTop = 36;
    static constexpr int kVisibleRows = (kFooterTop - kListTop) / kRowHeight;

    Tab& tab() { return tabs_[static_cast<std::size_t>(tab_)]; }
    const Row& currentRow() { return tab().rows[static_cast<std::size_t>(tab().selected)]; }
    // A row's chosen version (shared by the tabs).
    int versionOf(const Row& row)
    {
        const auto found = version_.find(row.versions[0]->key);
        const int v = found == version_.end() ? 0 : found->second;
        return std::clamp(v, 0, static_cast<int>(row.versions.size()) - 1);
    }
    const CatalogEntry& entryOf(const Row& row)
    {
        for (const CatalogEntry* e : row.versions)
            if (!playing_.empty() && e->key == playing_)
                return *e; // CURRENTLY PLAYING: the version marked
        return *row.versions[static_cast<std::size_t>(versionOf(row))];
    }
    const CatalogEntry& entry() { return entryOf(currentRow()); }

    // The previous / next version of the chosen game, around the ends.
    void switchVersion(int direction)
    {
        const Row& row = currentRow();
        const int count = static_cast<int>(row.versions.size());
        version_[row.versions[0]->key] = (versionOf(row) + direction + count) % count;
    }

    // ALL's rows: the game marked CURRENTLY PLAYING first, under its own
    // heading, then every group. Sets playingRow_ (-1: none shown).
    void showPlaying()
    {
        std::vector<Row> rows;
        playingRow_ = -1;
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (!playing_.empty() && e->key == playing_ && playingRow_ < 0) {
                    rows.push_back({&playingHeading_, {}});
                    rows.push_back(row);
                    playingRow_ = 1;
                }
        rows.insert(rows.end(), allRows_.begin(), allRows_.end());
        tabs_[0].rows = std::move(rows);
    }

    // The game marked CURRENTLY PLAYING (its version), if any.
    const CatalogEntry* markedEntry() const
    {
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (!playing_.empty() && e->key == playing_)
                    return e;
        return nullptr;
    }

    bool isPlaying(const Row& row) const
    {
        return std::any_of(row.versions.begin(), row.versions.end(),
                           [&](const CatalogEntry* e) { return e->key == playing_; });
    }

    // Square: marks the chosen game (its version) CURRENTLY PLAYING, or
    // clears the mark; kept in playing.txt.
    void togglePlaying()
    {
        const Row& row = currentRow();
        const CatalogEntry& chosen = entryOf(row);
        if (!row.isGame() || chosen.needs)
            return;
        const CatalogEntry* const game = row.versions[0];
        playing_ = isPlaying(row) && playing_ == chosen.key ? std::string() : chosen.key;
        if (playing_.empty())
            platform::fileSystem().remove(playingPath());
        else
            M_WriteFile(playingPath().c_str(), playing_.data(), static_cast<int>(playing_.size()));
        showPlaying();
        // In ALL the rows moved: back on the game, in its group.
        Tab& all = tabs_[0];
        const int from = playingRow_ >= 0 ? playingRow_ + 1 : 0;
        for (int i = from; i < static_cast<int>(all.rows.size()); ++i)
            if (!all.rows[static_cast<std::size_t>(i)].versions.empty() &&
                all.rows[static_cast<std::size_t>(i)].versions[0] == game) {
                all.selected = i;
                break;
            }
    }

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
    std::vector<NetRow> netRows() const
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
    static std::vector<std::string> joinTabTitles()
    {
        return {std::begin(kJoinTabNames), std::end(kJoinTabNames)};
    }
    static int joinTab() { return std::clamp(M_Settings().join_tab, 0, kJoinTabCount - 1); }
    // Another tab: AD-HOC or Wi-Fi as it needs (Wi-Fi begun once it rests,
    // kWifiSettleMs after), the row its first (LIST: the server last used).
    void setJoinTab(int tab)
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
    // LIST's ADD A SERVER: NAME and ADDRESS typed (the keyboard), or SAVE:
    // first in the list, chosen.
    void addServer()
    {
        if (addRow_ == 0) {
            std::string name = addServer_.name;
            if (platform::input().editText("SERVER'S NAME", name, kMaxServerName))
                addServer_.name = D_CleanName(name, kMaxServerName);
            addNote_.clear();
            return;
        }
        if (addRow_ == 1) {
            std::string address = addServer_.address;
            if (platform::input().editText("ITS ADDRESS (AND :PORT IF NOT 2342)", address, 64,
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
        putFirst(server);
        netRow_ = 0;
        adding_ = false;
        sound("DSPISTOL");
    }

    // ONLINE's SEARCH: every entry's fingerprint known first (a host
    // announces its game by it), then the network up and asking; GAMES
    // FOUND if it is, else why not, on ONLINE.
    void startBrowse(platform::PadButton cancel)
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
        const auto stop = static_cast<std::uint32_t>(cancel) |
                          static_cast<std::uint32_t>(platform::PadButton::Start);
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

    // The games found, in the log as the list changes: each with the game
    // of yours it plays (a start that does not join says why).
    void logFound()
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

    // A found game, told apart from the others (DETAILS follows it while
    // the list changes).
    static std::string keyOf(const NetFound& g)
    {
        return g.address + "|" + std::to_string(g.info.fingerprint) + "|" + g.info.title;
    }

    // The game DETAILS shows, if it is still waiting.
    const NetFound* detailsGame() const
    {
        for (const NetFound& g : found_)
            if (keyOf(g) == detailsKey_)
                return &g;
        return nullptr;
    }

    static std::uint64_t nowMs() { return platform::system().microseconds() / 1000; }

    void showFrame()
    {
        draw(nullptr);
        platform::video().present(screens[0]);
        AT_Frame();
    }

    std::uint32_t fingerprintOf(const CatalogEntry& e)
    {
        const auto known = fingerprints_.find(e.key);
        if (known != fingerprints_.end())
            return known->second;
        const std::uint32_t f = D_EntryFingerprint(e);
        fingerprints_.emplace(e.key, f);
        return f;
    }

    // The entry installed here that plays the game a host announced (the
    // one chosen in the list, if it does), or null.
    // The game of yours a found one plays: ours by its fingerprint; a
    // Chocolate Doom server's (no fingerprint, only which game) by the game
    // alone, no mods: id's IWAD before Freedoom's, its original release
    // before the BFG Edition's and the 2024 re-release's (Chocolate Doom
    // players play v1.9; another release is warned of in the waiting room).
    const CatalogEntry* entryForFound(const NetFound& found)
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
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (!e->needs && e->files.empty() && e->dehFiles.empty() &&
                    e->mode == found.gamemode && e->mission == found.gamemission &&
                    (!best || rank(*e) < rank(*best)))
                    best = e;
        return best;
    }

    // The program a found server runs, from its version ("CHOCOLATE DOOM",
    // "WOOF").
    static std::string portOf(const NetFound& found)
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

    // Whether a found server's program plays the original games' rules, as
    // ours do with Chocolate Doom (else, Boom's and MBF's descendants, Woof
    // and the like, may play their own: the game would go out of sync).
    static bool playsOriginalRules(const NetFound& found)
    {
        if (!found.chocolate)
            return true;
        const std::string port = portOf(found);
        return port == "CHOCOLATE DOOM" || port == "CRISPY DOOM" || port == "PSP DOOM";
    }

    // GAMES FOUND on the internet: its FILTER (Square). PLAYERS; GAMES, by
    // what joining them would be (as the rows' colours: PLAYABLE gold,
    // OTHER RULES red, MISSING MODS and LEGACY grey); MOST LAG.
    static constexpr const char* kPlayersNames[] = {"ALL", "EMPTY", "WITH PLAYERS"};
    static constexpr const char* kGamesNames[] = {"ALL", "PLAYABLE", "OTHER RULES", "MISSING MODS",
                                                  "LEGACY"};
    static constexpr int kPingLimits[] = {0, 50, 100, 150, 250};
    static int foundPlayers() { return std::clamp(M_Settings().found_players, 0, 2); }
    static int foundGames() { return std::clamp(M_Settings().found_games, 0, 4); }
    static int foundPing()
    {
        return std::clamp(M_Settings().found_ping, 0, static_cast<int>(std::size(kPingLimits)) - 1);
    }
    static std::string pingName(int n)
    {
        return n == 0 ? "ANY PING" : "UNDER " + std::to_string(kPingLimits[n]) + "MS";
    }
    // Which of GAMES a found server is (1 PLAYABLE ... 4 LEGACY).
    int gamesOf(const NetFound& g)
    {
        if (g.chocolate && !g.protocolKnown)
            return 4; // (before Chocolate Doom 3.0: another protocol)
        if (!entryForFound(g))
            return 3; // (its IWAD or mods not here)
        return playsOriginalRules(g) ? 1 : 2;
    }
    // Whether GAMES FOUND shows a server (the internet's: as filtered).
    bool shown(const NetFound& g)
    {
        if (!internet_)
            return true;
        if (foundPing() > 0 && g.ping > kPingLimits[foundPing()])
            return false;
        if ((foundPlayers() == 1 && g.joined > 0) || (foundPlayers() == 2 && g.joined == 0))
            return false;
        return foundGames() == 0 || gamesOf(g) == foundGames();
    }

    // A Chocolate Doom dedicated server nobody is on yet.
    static bool emptyServer(const NetFound& found)
    {
        return found.chocolate && found.joined == 0 && found.protocolKnown;
    }

    // GAMES FOUND -> SET UP THE GAME for an empty dedicated server: this
    // player will be its controller, so it chooses as HOST A GAME does.
    void openServerSetup(const NetFound& found)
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

    const CatalogEntry* entryFor(std::uint32_t fingerprint)
    {
        const CatalogEntry& chosen = entry();
        if (!chosen.needs && fingerprintOf(chosen) == fingerprint)
            return &chosen;
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (!e->needs && fingerprintOf(*e) == fingerprint)
                    return e;
        return nullptr;
    }

    // --- The launcher's music and sounds (SETTINGS) ------------------------

    // The WADs you have with songs: every game's and mod's files, each once.
    const std::vector<MusicWad>& musicWads()
    {
        scanWads();
        return musicWads_;
    }

    // The WADs you have with a font (STCFN...), under the data directory.
    const std::vector<std::string>& fontWads()
    {
        scanWads();
        return fontWads_;
    }

    // Every game's and mod's files, each once: those with songs, those with
    // a font (once: their directories are read).
    void scanWads()
    {
        if (musicFound_)
            return;
        musicFound_ = true;
        const std::string& dir = platform::fileSystem().dataDirectory();
        std::map<std::string, ScannedWad> cache = readScanCache();
        bool changed = false;
        std::vector<std::string> seen, seenRel;
        std::vector<std::uint32_t> songSets, fonts; // each once
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions) {
                std::vector<std::string> paths{e->iwad};
                paths.insert(paths.end(), e->files.begin(), e->files.end());
                for (const std::string& path : paths) {
                    if (path.empty() || std::find(seen.begin(), seen.end(), path) != seen.end())
                        continue;
                    seen.push_back(path);
                    const std::string rel =
                        path.compare(0, dir.size(), dir) == 0 ? path.substr(dir.size()) : path;
                    seenRel.push_back(rel);
                    // Known and unchanged: from the cache; else read.
                    ScannedWad& scanned = cache[rel];
                    const std::string identity = WadReader::identity(path);
                    if (identity.empty() || scanned.identity != identity) {
                        WadReader reader(path);
                        scanned.identity = identity;
                        scanned.songs = reader.names("D_");
                        scanned.music = reader.musicHash();
                        scanned.font = reader.fontHash();
                        scanned.fingerprint = 0; // (read again, below)
                        changed = true;
                    }
                    // Its part of the games' fingerprints (ONLINE finds the
                    // games hosts play by them): kept, so a search reads no
                    // WAD it knows.
                    if (scanned.fingerprint == 0) {
                        scanned.fingerprint = D_WadFingerprint(path);
                        changed = true;
                    } else {
                        D_KnowWadFingerprint(path, scanned.fingerprint);
                    }
                    if (scanned.music && std::find(songSets.begin(), songSets.end(),
                                                   scanned.music) == songSets.end()) {
                        songSets.push_back(scanned.music);
                        musicWads_.push_back({rel, scanned.songs});
                    }
                    if (scanned.font &&
                        std::find(fonts.begin(), fonts.end(), scanned.font) == fonts.end()) {
                        fonts.push_back(scanned.font);
                        fontWads_.push_back(rel);
                    }
                }
            }
        // WADs no longer there: forgotten.
        for (auto it = cache.begin(); it != cache.end();) {
            if (std::find(seenRel.begin(), seenRel.end(), it->first) == seenRel.end()) {
                it = cache.erase(it);
                changed = true;
            } else {
                ++it;
            }
        }
        if (changed)
            writeScanCache(cache);
        scanned_ = std::move(cache);
    }

    // What scanWads learnt of a WAD, kept for the next start (scan.cache in
    // the save directory: one line a WAD, its fields tab-separated).
    struct ScannedWad
    {
        std::string identity; // WadReader::identity: unchanged since?
        std::vector<std::string> songs;
        std::uint32_t music = 0, font = 0;
        std::uint32_t fingerprint = 0; // D_WadFingerprint (0: not yet)
    };

    static std::string scanCachePath()
    {
        return platform::fileSystem().saveDirectory() + "scan.cache";
    }

    static std::map<std::string, ScannedWad> readScanCache()
    {
        std::map<std::string, ScannedWad> cache;
        auto file = platform::fileSystem().open(scanCachePath(), platform::File::Mode::Read);
        if (!file || file->size() > (1 << 20))
            return cache;
        std::string text(static_cast<std::size_t>(file->size()), '\0');
        if (!file->readExact(text.data(), text.size()))
            return cache;
        std::size_t start = 0;
        while (start < text.size()) {
            std::size_t end = text.find('\n', start);
            if (end == std::string::npos)
                end = text.size();
            std::vector<std::string> fields;
            std::size_t f = start;
            for (std::size_t tab; (tab = text.find('\t', f)) < end; f = tab + 1)
                fields.push_back(text.substr(f, tab - f));
            fields.push_back(text.substr(f, end - f));
            // (5 fields before fingerprints were kept: read, its fingerprint
            // made once.)
            if (fields.size() == 5 || fields.size() == 6) {
                ScannedWad& w = cache[fields[0]];
                w.identity = fields[1];
                w.music = static_cast<std::uint32_t>(std::strtoul(fields[2].c_str(), nullptr, 16));
                w.font = static_cast<std::uint32_t>(std::strtoul(fields[3].c_str(), nullptr, 16));
                if (fields.size() == 6)
                    w.fingerprint =
                        static_cast<std::uint32_t>(std::strtoul(fields[5].c_str(), nullptr, 16));
                for (std::size_t s = 0; s < fields[4].size();) {
                    std::size_t space = fields[4].find(' ', s);
                    if (space == std::string::npos)
                        space = fields[4].size();
                    if (space > s)
                        w.songs.push_back(fields[4].substr(s, space - s));
                    s = space + 1;
                }
            }
            start = end + 1;
        }
        return cache;
    }

    static void writeScanCache(const std::map<std::string, ScannedWad>& cache)
    {
        std::string text;
        char hashes[32];
        for (const auto& [path, w] : cache) {
            if (w.identity.empty())
                continue; // (gone: forgotten)
            std::snprintf(hashes, sizeof(hashes), "%08x\t%08x", static_cast<unsigned>(w.music),
                          static_cast<unsigned>(w.font));
            text += path + "\t" + w.identity + "\t" + hashes + "\t";
            for (std::size_t i = 0; i < w.songs.size(); ++i)
                text += (i ? " " : "") + w.songs[i];
            std::snprintf(hashes, sizeof(hashes), "\t%08x", static_cast<unsigned>(w.fingerprint));
            text += hashes;
            text += '\n';
        }
        M_WriteFile(scanCachePath().c_str(), text.data(), static_cast<int>(text.size()));
    }

    static std::string fullPath(const std::string& path)
    {
        return path.front() == '/' || path.find(':') != std::string::npos
                   ? path
                   : platform::fileSystem().dataDirectory() + path;
    }

    static std::string upperName(const std::string& path)
    {
        std::string name = path.substr(path.find_last_of('/') + 1);
        for (char& c : name)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return name;
    }

    // FONT: "" AUTO (the first game's: ALL lists id's games first), "*"
    // each game's own, else a WAD's (one removed since: AUTO's).
    static constexpr const char* kEachGamesFont = "*";

    bool fontMissing()
    {
        const std::string chosen = M_Settings().launcher_font_wad;
        if (chosen.empty() || chosen == kEachGamesFont)
            return false;
        const std::string path = fullPath(chosen);
        const Look& look = lookOf(path);
        return std::none_of(std::begin(look.font), std::end(look.font),
                            [](const std::vector<std::uint8_t>& g) { return g.size() >= 8; });
    }

    // AUTO's: an official Doom game's (id's, not Freedoom), else the
    // fallback look's game.
    std::string autoFont() const
    {
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (!e->freedoom && !e->iwad.empty() && lookOf(e->iwad).ok)
                    return e->iwad;
        return fallback_;
    }

    void applyFont()
    {
        const std::string chosen = M_Settings().launcher_font_wad;
        const std::string automatic = autoFont();
        g_fontLook = automatic.empty() ? nullptr : &lookOf(automatic);
        if (chosen == kEachGamesFont) {
            g_fontLook = nullptr;
        } else if (!chosen.empty() && !fontMissing()) {
            const std::string path = fullPath(chosen);
            g_fontLook = &lookOf(path);
        }
    }

    std::string fontName()
    {
        const std::string chosen = M_Settings().launcher_font_wad;
        if (chosen == kEachGamesFont)
            return "EACH GAME'S OWN";
        if (chosen.empty()) {
            const std::string automatic = autoFont();
            return automatic.empty() ? "AUTO" : "AUTO (" + upperName(automatic) + ")";
        }
        return upperName(chosen) + (fontMissing() ? " (MISSING)" : "");
    }

    // YOUR NAME: as typed (D_CleanName), else the system's nickname.
    std::string nameShown()
    {
        const std::string typed = D_CleanName(M_Settings().player_name);
        return typed.empty() ? D_PlayerName() : typed; // (else the PSP's nickname)
    }

    // The on-screen keyboard; empty: the system's nickname again.
    void typeName()
    {
        std::string name = M_Settings().player_name;
        if (!platform::input().editText("YOUR NAME (EMPTY: THE SYSTEM'S)", name, kMaxPlayerName))
            return;
        setText(M_EditSettings().player_name, D_CleanName(name));
    }

    // YOUR ICON: NONE (the colour's head), then each PNG in icons/ (under
    // the data directory), by name.
    std::vector<std::string> iconFiles()
    {
        std::vector<std::string> files;
        for (const std::string& name :
             platform::fileSystem().list(platform::fileSystem().saveDirectory() + "icons/")) {
            // (not hidden files: macOS leaves ._name.png beside each)
            if (name.size() > 4 && name[0] != '.' &&
                strcasecmp(name.c_str() + name.size() - 4, ".png") == 0)
                files.push_back("icons/" + name);
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    // The icon before or after `icon`: NONE, then each in icons/.
    std::string nextIcon(const std::string& icon, int turn)
    {
        std::vector<std::string> choices{""};
        const auto files = iconFiles();
        choices.insert(choices.end(), files.begin(), files.end());
        const auto found = std::find(choices.begin(), choices.end(), icon);
        const int count = static_cast<int>(choices.size());
        const int at = found == choices.end() ? 0 : static_cast<int>(found - choices.begin());
        return choices[static_cast<std::size_t>(((at + turn) % count + count) % count)];
    }

    void changeIcon(int turn)
    {
        setText(M_EditSettings().player_icon, nextIcon(M_Settings().player_icon, turn));
    }

    // An icon's name as shown (YOUR ICON's, or a bot's).
    std::string iconName(const Look& look, const std::string& chosen)
    {
        if (chosen.empty())
            return "NONE"; // (the colour's head)
        std::string name = upperName(chosen);
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".PNG") == 0)
            name.resize(name.size() - 4); // (the name alone)
        return name + (iconPreview(look, chosen) ? "" : " (MISSING)");
    }

    // An icon (YOUR ICON, a bot's) as the game will show it, in this look's
    // palette; null if none chosen, or the file is gone or no picture.
    // Made once a file.
    const std::vector<std::uint8_t>* iconPreview(const Look& look, const std::string& chosen)
    {
        if (chosen.empty() || look.playpal.size() < 768)
            return nullptr;
        const std::string key =
            chosen + "|" + std::to_string(reinterpret_cast<std::uintptr_t>(&look));
        auto found = iconPreviews_.find(key);
        if (found == iconPreviews_.end()) {
            std::vector<std::uint8_t> patch;
            auto file = platform::fileSystem().open(platform::fileSystem().saveDirectory() + chosen,
                                                    platform::File::Mode::Read);
            PlayerIcon icon;
            if (file && file->size() <= (4 << 20)) {
                std::vector<std::uint8_t> png(static_cast<std::size_t>(file->size()));
                if (file->readExact(png.data(), png.size()) &&
                    D_IconFromPng(png.data(), png.size(), look.playpal.data(), icon))
                    patch = D_IconPatch(icon);
            }
            found = iconPreviews_.emplace(key, std::move(patch)).first;
        }
        return found->second.empty() ? nullptr : &found->second;
    }

    // FONT: AUTO, EACH GAME'S OWN, then each WAD with a font.
    void changeFont(int turn)
    {
        std::vector<std::string> choices{"", kEachGamesFont};
        const auto& wads = fontWads();
        choices.insert(choices.end(), wads.begin(), wads.end());
        const auto found =
            std::find(choices.begin(), choices.end(), std::string(M_Settings().launcher_font_wad));
        const int count = static_cast<int>(choices.size());
        int at = found == choices.end() ? 0 : static_cast<int>(found - choices.begin());
        // One not listed for having the same letters as one that is: there.
        const std::uint32_t font = scannedOf(M_Settings().launcher_font_wad).font;
        for (std::size_t i = 0; found == choices.end() && font && i < wads.size(); ++i)
            if (scannedOf(wads[i]).font == font)
                at = static_cast<int>(i) + 2;
        setText(M_EditSettings().launcher_font_wad,
                choices[static_cast<std::size_t>(((at + turn) % count + count) % count)]);
        applyFont();
    }

    // The setting's WAD among them; -1 if none chosen, or it is not there
    // (removed since).
    int musicIndex()
    {
        const std::string chosen = M_Settings().launcher_music_wad;
        const auto& wads = musicWads();
        for (int i = 0; i < static_cast<int>(wads.size()); ++i)
            if (wads[static_cast<std::size_t>(i)].path == chosen)
                return i;
        // One not listed for having the same songs as one that is: that one.
        const std::uint32_t music = scannedOf(chosen).music;
        for (int i = 0; i < static_cast<int>(wads.size()) && music; ++i)
            if (scannedOf(wads[static_cast<std::size_t>(i)].path).music == music)
                return i;
        return -1;
    }

    // What the scan knows of a WAD (under the data directory): nothing if
    // it is not there.
    ScannedWad scannedOf(const std::string& path)
    {
        scanWads();
        const auto found = scanned_.find(path);
        return found == scanned_.end() ? ScannedWad() : found->second;
    }

    std::string musicName()
    {
        const std::string chosen = M_Settings().launcher_music_wad;
        if (chosen.empty())
            return "NONE";
        return upperName(chosen) + (musicIndex() < 0 ? " (MISSING)" : "");
    }

    std::string songName()
    {
        const std::string song = M_Settings().launcher_music_song;
        if (musicIndex() < 0 || song.size() < 3)
            return "-";        // (none chosen, or its WAD is gone)
        return song.substr(2); // D_RUNNIN: RUNNIN
    }

    // A GENMIDI bank for a WAD without one: the first game's that has one.
    const std::vector<std::uint8_t>& anyGenmidi()
    {
        if (!genmidiFound_) {
            genmidiFound_ = true;
            for (const Row& row : allRows_)
                for (const CatalogEntry* e : row.versions)
                    if (genmidi_.empty() && !e->iwad.empty())
                        genmidi_ = WadReader(e->iwad).read("GENMIDI");
        }
        return genmidi_;
    }

    // The setting's song, looping; nothing (silence) when none is chosen
    // or its WAD or song is not there.
    void playMusic()
    {
        const std::string chosen = M_Settings().launcher_music_wad;
        const std::string song = M_Settings().launcher_music_song;
        if (!M_Settings().launcher_music || chosen.empty() || song.empty() || musicIndex() < 0) {
            if (M_Settings().launcher_music && !chosen.empty())
                I_Printf("launcher: music: %s is not there: none\n", chosen.c_str());
            I_PlayLauncherSong(nullptr, 0, nullptr, 0);
            return;
        }
        WadReader wad(fullPath(chosen));
        const std::vector<std::uint8_t> data = wad.read(song.c_str());
        std::vector<std::uint8_t> bank = wad.read("GENMIDI");
        if (bank.empty())
            bank = anyGenmidi();
        I_Printf("launcher: music: %s from %s%s\n", song.c_str(), chosen.c_str(),
                 data.empty() ? " (not found: none)" : "");
        I_PlayLauncherSong(bank.empty() ? nullptr : bank.data(), bank.size(),
                           data.empty() ? nullptr : data.data(), data.size());
    }

    static void setText(const char*& setting, const std::string& value)
    {
        setting = strdup(value.c_str()); // (kept, as the config's strings are)
    }

    // MUSIC FROM: NONE, then each WAD with songs (each set of songs once); a
    // WAD chosen starts on its title song (else its first level's).
    void changeMusic(int turn)
    {
        const auto& wads = musicWads();
        const int count = static_cast<int>(wads.size()) + 1; // and NONE
        const int at = musicIndex() + 1;                     // NONE (or missing): 0
        const int next = ((at + turn) % count + count) % count;
        if (next == 0) {
            setText(M_EditSettings().launcher_music_wad, "");
            setText(M_EditSettings().launcher_music_song, "");
        } else {
            const MusicWad& wad = wads[static_cast<std::size_t>(next - 1)];
            std::string song = wad.songs.front();
            // Its title song, else its first level's.
            for (const char* title : {"D_INTRO", "D_DM2TTL", "D_INTROA", "D_E1M1", "D_RUNNIN"})
                if (std::find(wad.songs.begin(), wad.songs.end(), title) != wad.songs.end()) {
                    song = title;
                    break;
                }
            setText(M_EditSettings().launcher_music_wad, wad.path);
            setText(M_EditSettings().launcher_music_song, song);
        }
        playMusic();
    }

    // SONG: the chosen WAD's songs, around.
    void changeSong(int turn)
    {
        const int at = musicIndex();
        if (at < 0)
            return;
        const auto& songs = musicWads()[static_cast<std::size_t>(at)].songs;
        const auto found =
            std::find(songs.begin(), songs.end(), std::string(M_Settings().launcher_music_song));
        const int count = static_cast<int>(songs.size());
        const int index = found == songs.end() ? 0 : static_cast<int>(found - songs.begin());
        setText(M_EditSettings().launcher_music_song,
                songs[static_cast<std::size_t>(((index + turn) % count + count) % count)]);
        playMusic();
    }

    // One of Doom's menu sounds (DSPSTOP...), from the game whose look the
    // launcher falls back on; none if SOUNDS is off or it has none.
    void sound(const char* name)
    {
        if (!M_Settings().launcher_sounds || fallback_.empty())
            return;
        auto found = sounds_.find(name);
        if (found == sounds_.end())
            found = sounds_.emplace(name, WadReader(fallback_).read(name)).first;
        if (!found->second.empty())
            I_PlayLauncherSound(found->second.data(), found->second.size());
    }

    // How deep a screen is: going deeper sounds as a menu opening, back up
    // as one closing.
    static int depth(Screen screen)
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

    // The chosen game about to start: remembered, its loading notice shown.
    void showStarting(const CatalogEntry& chosen)
    {
        M_WriteFile(choicePath().c_str(), chosen.key.data(), static_cast<int>(chosen.key.size()));
        sound("DSPISTOL");
        // Loading takes a few seconds with nothing else on screen.
        draw(&chosen);
        platform::video().present(screens[0]);
        AT_Frame();
    }

    // The chosen game's GAME DETAILS (its START rows kept while it stays
    // the one chosen).
    void openDetails()
    {
        screen_ = Screen::GameDetails;
        if (start_.key != entry().key) {
            start_ = StartSetup{entry().key};
            startRow_ = 0;
            detailsPage_ = 0;
        }
        finished_ = DR_Read(cacheName(entry()));
        cacheBytes_ = DC_GameBytes(cacheName(entry()));
        cacheLevels_ = R_HwKeptLevels(cacheName(entry()));
    }

    // ONLINE (joining), or HOST A GAME of the chosen game (from its
    // DETAILS: ad-hoc or over Wi-Fi as ONLINE's tab last used).
    void openMultiplayer(bool host)
    {
        screen_ = Screen::Multiplayer;
        net_.host = host;
        netRow_ = 0;
        wifiChangedAt_ = 0;
        servers_ = readServers();
        net_.address =
            std::clamp(net_.address, 0, std::max(0, static_cast<int>(servers_.size()) - 1));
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

    // --- SERVERS: saved servers, by name -------------------------------------

    // servers.txt: a line each, NAME<tab>ADDRESS (or just an address,
    // which names it). The first time, the addresses typed before
    // (addresses.txt) become servers named by their address.
    static std::string serversPath()
    {
        return platform::fileSystem().saveDirectory() + "servers.txt";
    }

    static std::string readSmallText(const std::string& path)
    {
        auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
        if (!file || file->size() > (64 << 10))
            return {};
        std::string text(static_cast<std::size_t>(file->size()), '\0');
        return file->readExact(text.data(), text.size()) ? text : std::string();
    }

    static std::string trimmed(const std::string& text)
    {
        std::size_t a = 0, b = text.size();
        while (a < b && static_cast<unsigned char>(text[a]) <= ' ')
            ++a;
        while (b > a && static_cast<unsigned char>(text[b - 1]) <= ' ')
            --b;
        return text.substr(a, b - a);
    }

    static std::vector<Server> readServers()
    {
        std::vector<Server> list;
        const bool saved = platform::fileSystem().exists(serversPath());
        const std::string text = readSmallText(
            saved ? serversPath() : platform::fileSystem().saveDirectory() + "addresses.txt");
        std::size_t start = 0;
        while (start < text.size() && list.size() < kMaxServers) {
            std::size_t end = text.find('\n', start);
            if (end == std::string::npos)
                end = text.size();
            const std::string line = text.substr(start, end - start);
            const std::size_t tab = line.find('\t');
            Server server;
            server.address = trimmed(tab == std::string::npos ? line : line.substr(tab + 1));
            server.name = D_CleanName(tab == std::string::npos ? server.address
                                                               : trimmed(line.substr(0, tab)),
                                      kMaxServerName);
            if (!server.address.empty())
                list.push_back(server);
            start = end + 1;
        }
        return list;
    }

    void writeServers() const
    {
        std::string text;
        for (const Server& server : servers_)
            text += server.name + "\t" + server.address + "\n";
        M_WriteFile(serversPath().c_str(), text.data(), static_cast<int>(text.size()));
    }

    // CUSTOMIZATION: BOTS, kept in bots.txt: a line each, its NAME, SKILL
    // (0-4) and ICON split by tabs. None saved yet: three to start with.
    static constexpr std::size_t kMaxBots = 16;

    // The default icons in icons/: each not there written (one deleted
    // comes back).
    static void installDefaultIcons()
    {
        const std::string dir = platform::fileSystem().saveDirectory() + "icons/";
        platform::fileSystem().makeDirectory(dir);
        for (const DefaultIcon& icon : kDefaultIcons)
            if (!platform::fileSystem().exists(dir + icon.name))
                M_WriteFile((dir + icon.name).c_str(), icon.data, static_cast<int>(icon.size));
    }
    static std::string botsPath() { return platform::fileSystem().saveDirectory() + "bots.txt"; }

    static std::vector<BotProfile> readBots()
    {
        if (!platform::fileSystem().exists(botsPath()))
            return {{"BLAZE", 2, "icons/BLAZE.PNG"},
                    {"HAWK", 2, "icons/HAWK.PNG"},
                    {"VIPER", 2, "icons/VIPER.PNG"}};
        std::vector<BotProfile> list;
        const std::string text = readSmallText(botsPath());
        std::size_t start = 0;
        while (start < text.size() && list.size() < kMaxBots) {
            std::size_t end = text.find('\n', start);
            if (end == std::string::npos)
                end = text.size();
            std::vector<std::string> fields;
            std::size_t from = start;
            while (true) {
                const std::size_t tab = text.find('\t', from);
                if (tab == std::string::npos || tab >= end) {
                    fields.push_back(trimmed(text.substr(from, end - from)));
                    break;
                }
                fields.push_back(trimmed(text.substr(from, tab - from)));
                from = tab + 1;
            }
            BotProfile bot;
            bot.name = D_CleanName(fields[0]);
            int skill = 2;
            if (fields.size() > 1 && M_ParseInt(fields[1].c_str(), skill))
                bot.skill = std::clamp(skill, 0, 4);
            if (fields.size() > 2)
                bot.icon = fields[2];
            const bool taken = std::any_of(list.begin(), list.end(), [&](const BotProfile& b) {
                return strcasecmp(b.name.c_str(), bot.name.c_str()) == 0;
            });
            if (!bot.name.empty() && !taken)
                list.push_back(bot);
            start = end + 1;
        }
        return list;
    }

    void writeBots() const
    {
        std::string text;
        for (const BotProfile& bot : bots_)
            text += bot.name + "\t" + std::to_string(bot.skill) + "\t" + bot.icon + "\n";
        M_WriteFile(botsPath().c_str(), text.data(), static_cast<int>(text.size()));
    }

    // A new bot's name: the first of these not taken, else BOT n.
    std::string newBotName() const
    {
        auto taken = [this](const std::string& name) {
            return std::any_of(bots_.begin(), bots_.end(), [&](const BotProfile& b) {
                return strcasecmp(b.name.c_str(), name.c_str()) == 0;
            });
        };
        static const char* const kNames[] = {"BLAZE", "HAWK",  "VIPER", "RAVEN", "GHOST", "TITAN",
                                             "FANG",  "NOVA",  "BLADE", "STORM", "WOLF",  "REAPER",
                                             "COBRA", "SPIKE", "ONYX",  "HUNTER"};
        for (const char* name : kNames)
            if (!taken(name))
                return name;
        for (int n = 1;; ++n)
            if (!taken("BOT " + std::to_string(n)))
                return "BOT " + std::to_string(n);
    }

    // The bot edited kept (a name no other bot has), back to the list.
    void saveBot()
    {
        for (std::size_t i = 0; i < bots_.size(); ++i)
            if (static_cast<int>(i) != editingIndex_ &&
                strcasecmp(bots_[i].name.c_str(), editing_.name.c_str()) == 0) {
                editNote_ = "ANOTHER BOT IS CALLED " + editing_.name;
                return;
            }
        if (editingIndex_ >= 0 && editingIndex_ < static_cast<int>(bots_.size())) {
            bots_[static_cast<std::size_t>(editingIndex_)] = editing_;
            botRow_ = editingIndex_;
        } else {
            bots_.push_back(editing_);
            botRow_ = static_cast<int>(bots_.size()) - 1;
        }
        writeBots();
        sound("DSPISTOL");
        screen_ = Screen::Customize;
    }

    // Bot `index` gone: HOST A GAME's places keep the others.
    void deleteBot(int index)
    {
        bots_.erase(bots_.begin() + index);
        writeBots();
        for (int& bot : net_.bots)
            bot = bot == index + 1 ? 0 : bot > index + 1 ? bot - 1 : bot;
    }

    // LIST's server (net_.address: its index), on that tab, if there is one.
    const Server* chosenServer() const
    {
        return joinTab() == kTabList && net_.address >= 0 &&
                       net_.address < static_cast<int>(servers_.size())
                   ? &servers_[static_cast<std::size_t>(net_.address)]
                   : nullptr;
    }

    // A server first (new, or moved up: the last used first), chosen.
    void putFirst(Server server) // (a copy: it may be one of servers_)
    {
        servers_.erase(std::remove_if(servers_.begin(), servers_.end(),
                                      [&](const Server& s) { return s.address == server.address; }),
                       servers_.end());
        servers_.insert(servers_.begin(), server);
        if (servers_.size() > kMaxServers)
            servers_.resize(kMaxServers);
        writeServers();
        net_.address = 0;
    }

    // A server's name and address, on the keyboard; false if left.
    static bool editServer(Server& server)
    {
        std::string name = server.name;
        if (!platform::input().editText("SERVER'S NAME", name, kMaxServerName))
            return false;
        std::string address = server.address;
        if (!platform::input().editText("ITS ADDRESS (AND :PORT)", address, 64,
                                        platform::Input::TextKind::Address))
            return false;
        name = D_CleanName(name, kMaxServerName);
        address = trimmed(address);
        if (address.empty())
            return false;
        server.name = name.empty() ? D_CleanName(address, kMaxServerName) : name;
        server.address = address;
        return true;
    }

    // The maps a game can start on: MAP01 to MAP32, or E1M1 to the last
    // episode's ninth (the first with the shareware; the fourth with
    // Ultimate Doom; further for an add-on starting beyond, as SIGIL's
    // fifth).
    int lastEpisode(const CatalogEntry& e) const
    {
        return std::max(e.mode == shareware ? 1 : e.mode == retail ? 4 : 3, e.firstEpisode);
    }

    void changeNet(NetRow row, int turn)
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
            net_.save = choices[static_cast<std::size_t>(
                cycle(now, 0, static_cast<int>(choices.size()) - 1))];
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

    // The saves of the entry HOST A GAME is for (its slots, read once: the
    // PSP's system reads each a moment).
    struct SavedSlot
    {
        bool used = false;
        SaveSummary summary;
    };
    void scanSaves(const CatalogEntry& e)
    {
        if (savesScanned_ && savesOf_ == e.saveId)
            return;
        platform::saveStorage().setGame(e.saveId, e.title);
        for (int slot = 0; slot < SAVESLOTS; ++slot) {
            SavedSlot& saved = saves_[static_cast<std::size_t>(slot)];
            std::vector<std::uint8_t> data;
            saved.used = platform::saveStorage().read(slot, data) &&
                         G_ReadSaveSummary(data.data(), data.size(), saved.summary);
        }
        savesOf_ = e.saveId;
        savesScanned_ = true;
        I_Printf("launcher: saves of %s read\n", e.title.c_str());
    }

    std::string savedGameName(const CatalogEntry& e, int slot) const
    {
        const SaveSummary& summary = saves_[static_cast<std::size_t>(slot)].summary;
        char map[16];
        if (e.mode == commercial)
            std::snprintf(map, sizeof(map), "MAP%02d", summary.map);
        else
            std::snprintf(map, sizeof(map), "E%dM%d", summary.episode, summary.map);
        return std::string(map) + ": " + summary.description; // (drawn in capitals)
    }

    std::string netMapName(const CatalogEntry& e) const
    {
        char name[16];
        if (e.mode == commercial)
            std::snprintf(name, sizeof(name), "MAP%02d", net_.map);
        else
            std::snprintf(name, sizeof(name), "E%dM%d", net_.episode, net_.map);
        return name;
    }

    // Bot n's (1 the first made): its skill, BOT SKILL's for all, else its
    // own (0 EASY .. 4 NIGHTMARE); its name; its icon.
    const BotProfile& botOf(int bot) const
    {
        static const BotProfile kNone{"BOT", 2, ""};
        return bot >= 1 && bot <= static_cast<int>(bots_.size())
                   ? bots_[static_cast<std::size_t>(bot - 1)]
                   : kNone;
    }
    int botSkill(int bot) const
    {
        return std::clamp(net_.botSkill >= 0 ? net_.botSkill : botOf(bot).skill, 0, 4);
    }
    std::string botName(int bot) const { return botOf(bot).name; }
    static constexpr const char* kBotSkills[] = {"EASY", "NORMAL", "HARD", "VERY HARD",
                                                 "NIGHTMARE"};

    // -bot's arguments for bot n in place `slot` (0-3).
    std::vector<std::string> botArguments(int slot, int bot) const
    {
        std::vector<std::string> args{"-bot", std::to_string(slot + 1), botName(bot),
                                      std::to_string(botSkill(bot))};
        if (!botOf(bot).icon.empty())
            args.push_back(botOf(bot).icon);
        return args;
    }

    // The game's arguments for the network game set up (sys/i_net).
    std::vector<std::string> netArguments(const CatalogEntry& e) const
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

public:
    const std::vector<std::string>& netArgs() const { return netArgs_; }

private:
    // To the previous / next game in the tab (past the headings).
    void step(int direction)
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

    // A button's next / previous action (one it has from default.cfg that
    // is none of these counts as the last).
    void turnBinding(int button, int direction)
    {
        const std::vector<Action> list = actions();
        int& key = M_EditSettings().pad_bindings[button];
        int at = static_cast<int>(list.size()) - 1;
        for (int i = 0; i < static_cast<int>(list.size()); ++i)
            if (list[static_cast<std::size_t>(i)].key == key)
                at = i;
        const int count = static_cast<int>(list.size());
        at = (at + direction + count) % count;
        key = list[static_cast<std::size_t>(at)].key;
    }

    static const char* actionName(int key)
    {
        for (const Action& a : actions())
            if (a.key == key)
                return a.name;
        return "OTHER KEY";
    }

    // To the previous / next tab, around the ends.
    void switchTab(int direction)
    {
        const int count = static_cast<int>(tabs_.size());
        tab_ = (tab_ + direction + count) % count;
    }

    // The tabs: as many as fit around the current one, between the L and R
    // buttons that switch them.
    void drawTabs(const Look& look)
    {
        std::vector<std::string> titles;
        titles.reserve(tabs_.size());
        for (const Tab& t : tabs_)
            titles.push_back(t.title);
        drawTabBar(look, titles, tab_);
    }

    // `titles`' tab bar, `current` underlined (ONLINE's too).
    static void drawTabBar(const Look& look, const std::vector<std::string>& titles, int current)
    {
        constexpr int gap = kTabGap;
        const int count = static_cast<int>(titles.size());
        auto width = [&](int g) { return textWidth(look, titles[static_cast<std::size_t>(g)]); };
        const int shoulder = V_ButtonAdvance(V_ButtonChar(PadGlyph::L), true) - 1;
        const int buttonRoom = 4 + shoulder + 6; // a button and a gap, each side
        const int kSpace = SCREENWIDTH - 2 * buttonRoom;
        int first = current;
        int last = current;
        int used = width(current);
        for (bool grew = true; grew;) {
            grew = false;
            if (last + 1 < count && used + gap + width(last + 1) <= kSpace) {
                used += gap + width(++last);
                grew = true;
            }
            if (first > 0 && used + gap + width(first - 1) <= kSpace) {
                used += gap + width(--first);
                grew = true;
            }
        }
        int x = (SCREENWIDTH - used) / 2;
        for (int g = first; g <= last; ++g) {
            const bool shown = g == current;
            drawText(look, x, kTabsTop, titles[static_cast<std::size_t>(g)],
                     shown ? look.white : look.grey);
            if (shown) {
                // Underlined.
                const std::uint8_t underline = look.whiteIndex;
                for (int ux = x; ux < x + width(g); ++ux)
                    screens[0][(kTabsTop + 9) * SCREENWIDTH + ux] = underline;
            }
            x += width(g) + gap;
        }
        if (count > 1) {
            const byte* pal = look.playpal.data();
            V_DrawButton(4, kTabsTop, V_ButtonChar(PadGlyph::L), pal, true);
            V_DrawButton(SCREENWIDTH - 4 - shoulder, kTabsTop, V_ButtonChar(PadGlyph::R), pal,
                         true);
        }
    }

    // HOST A GAME or SET UP THE GAME: the chosen game, the settings.
    void drawMultiplayer(const Look& look, const std::string& ok, const std::string& backKey)
    {
        if (!net_.host && setUpServer_.empty()) {
            drawJoin(look, ok, backKey);
            return;
        }
        const CatalogEntry& e = entry();
        const bool setUp = !setUpServer_.empty();
        const std::string heading = setUp ? "SET UP THE GAME" : "HOST A GAME";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const std::string game = fit(
            look, e.title + (e.version.empty() ? "" : " (" + e.version + ")"), SCREENWIDTH - 24);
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
                value = net_.botSkill < 0 ? "EACH BOT'S OWN"
                                          : kBotSkills[std::clamp(net_.botSkill, 0, 4)];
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
            note = net_.botSkill < 0 ? "SET IN OPTIONS: CUSTOMIZATION"
                                     : "EVERY BOT PLAYS AT THIS SKILL";
        else if (netRow_ < static_cast<int>(rows.size()) &&
                 rows[static_cast<std::size_t>(netRow_)] == kNetPublic)
            note = net_.listed ? "ANYONE ONLINE FINDS IT, AND YOUR ADDRESS"
                               : "ONLY WHO YOU TELL YOUR ADDRESS CAN JOIN";
        else if (netRow_ < static_cast<int>(rows.size()) &&
                 rows[static_cast<std::size_t>(netRow_)] == kNetStart) {
            const bool none = savesScanned_ && savesOf_ == e.saveId &&
                              std::none_of(saves_.begin(), saves_.end(),
                                           [](const SavedSlot& s) { return s.used; });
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

    // (Wi-Fi AUTO: the remembered network, connecting meanwhile; only if it
    // failed, `troubleOnly`: ONLINE's tabs say nothing they need not.)
    void drawWifiStatus(const Look& look, bool troubleOnly = false) const
    {
        if (!net_.wifi)
            return;
        const std::string wifi = I_WifiStatus();
        const bool trouble = wifi.find("DID NOT") != std::string::npos;
        if (!wifi.empty() && (trouble || !troubleOnly))
            drawText(look, kFooterEdge, kFooterTop - 10,
                     fit(look, wifi, SCREENWIDTH - 2 * kFooterEdge),
                     wifi.find("DID NOT") != std::string::npos ? look.gold : look.grey);
    }

    // ONLINE's lists (its tabs' and the games found): rows kOnlineRow apart,
    // a line between each (no frame), drawn even with nothing in them; room
    // kept under them for the Wi-Fi line.
    static constexpr int kOnlineRow = 12;
    static constexpr int kPanelLeft = 10;
    static int panelRows(int top) { return (kFooterTop - 14 - (top - 3)) / kOnlineRow; }
    static int panelRight() { return SCREENWIDTH - 10; }
    static void drawPanel(const Look& look, int top)
    {
        const int rows = panelRows(top);
        const int y0 = top - 3;
        const auto line = static_cast<std::uint8_t>(nearest(look.playpal, 64, 64, 64));
        for (int r = 1; r < rows; ++r)
            for (int x = kPanelLeft; x <= panelRight(); ++x)
                screens[0][(y0 + r * kOnlineRow) * SCREENWIDTH + x] = line;
    }

    // The games lists' columns: NAME, ADDRESS (the port only if not 2342),
    // PING and PLAYERS, from these x (PING and PLAYERS end there).
    static constexpr int kColName = 24, kColAddress = 120, kColPingEnd = 238;
    static int colPlayersEnd() { return panelRight() - 4; }
    static std::string shortAddress(const std::string& address)
    {
        const std::string port = ":2342";
        if (address.size() > port.size() &&
            address.compare(address.size() - port.size(), port.size(), port) == 0)
            return address.substr(0, address.size() - port.size());
        return address;
    }
    // A games list's header, or LIST's (servers: NAME, ADDRESS).
    static void drawColumns(const Look& look, int y, bool games)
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

    // ONLINE's bottom line, the same on every tab and in the games found:
    // ✕ INFO (greyed out with no game chosen), □ the tab's own (ADD,
    // FILTER; "" none), △ SEARCH, ○ BACK, START PLAY (greyed out with
    // nothing that can be joined chosen).
    static std::vector<V_Hint> onlineHints(bool chosen, bool canPlay,
                                           const std::string& square = "")
    {
        return {{V_ConfirmButton(), "INFO", {}, !chosen},
                {PadGlyph::Square, square},
                {PadGlyph::Triangle, "SEARCH"},
                {V_BackButton(), "BACK"},
                {PadGlyph::Start, "PLAY", {}, !canPlay}};
    }

    // ONLINE (joining or, Square, hosting): a tab for each way to find
    // games (L and R); below, what the buttons do there.
    void drawJoin(const Look& look, const std::string& ok, const std::string& backKey)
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

    // LIST's ADD A SERVER: a panel over the list.
    void drawAddServer(const Look& look)
    {
        const int kLeft = (SCREENWIDTH - 260) / 2, kRight = kLeft + 260;
        constexpr int kTop = 56, kBottom = 140;
        const std::uint8_t* dark = &look.colormap[28 * 256];
        for (int y = kTop; y < kBottom; ++y)
            for (int x = kLeft; x < kRight; ++x) {
                std::uint8_t& p = screens[0][y * SCREENWIDTH + x];
                p = y == kTop || y == kBottom - 1 || x == kLeft || x == kRight - 1 ? look.whiteIndex
                                                                                   : dark[p];
            }
        const std::string title = "ADD A SERVER";
        drawText(look, (SCREENWIDTH - textWidth(look, title)) / 2, kTop + 6, title, look.gold);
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
            const std::string value =
                fit(look, rows[i].second.empty() ? "-" : rows[i].second,
                    right - (kLeft + 16) - textWidth(look, rows[i].first) - 10);
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
            drawPencil(look, kRight - 10 - 9, y);
        }
        y += kRowHeight / 2;
        const bool selected = addRow_ == 2;
        if (selected)
            drawText(look, kLeft + 6, y, ">", look.white);
        drawText(look, kLeft + 16, y, "SAVE", selected ? look.gold : nullptr);
        const std::string note = !addNote_.empty()         ? addNote_
                                 : addServer_.name.empty() ? "NO NAME: NAMED BY ITS ADDRESS"
                                                           : "";
        drawText(look, (SCREENWIDTH - textWidth(look, fit(look, note, 240))) / 2, kBottom - 14,
                 fit(look, note, 240), addNote_.empty() ? look.grey : look.gold);
        drawFooter(look, {"",
                          Tone::Grey,
                          {{V_ConfirmButton(), addRow_ == 2 ? "SAVE" : "TYPE"},
                           {V_BackButton(), "CANCEL"}}});
    }

    // GAMES FOUND: the games waiting for players, those installed here
    // joinable.
    static std::string upperCase(std::string text)
    {
        for (char& c : text)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return text;
    }

    static constexpr const char* kModeNames[] = {"CO-OP", "DEATHMATCH", "ALTDEATH"};
    static constexpr const char* kSkillNames[] = {"I'M TOO YOUNG TO DIE", "HEY, NOT TOO ROUGH",
                                                  "HURT ME PLENTY", "ULTRA-VIOLENCE", "NIGHTMARE!"};

    // A button at the bottom and what it does there ("": left out, the
    // others close up).
    using Hint = V_Hint;
    enum class Tone
    {
        Grey,
        Warn, // (the font's own red)
        Gold,
    };
    // The bottom of a screen, every screen's the same way: a note (at its
    // right, the game list's SELECT), and below it the buttons: from the
    // left in V_HintRank's order (Cross, Square, Triangle, Circle), START
    // and SELECT at the right (or `instead`, in gold: what stops a game
    // playing); kFooterEdge from both sides, closer together when full.
    struct Footer
    {
        std::string note;
        Tone tone = Tone::Grey;
        std::vector<Hint> hints;
        std::string instead;
        Hint noteRight{PadGlyph::Select, ""};
    };
    static void drawFooter(const Look& look, const Footer& f)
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

    // A small pencil (YOUR NAME is typed, not chosen), its tip at the left,
    // in this look's colours; returns its width.
    static int drawPencil(const Look& look, int x, int y)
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

    // OPTIONS: CUSTOMIZATION: BOTS, the bots made (each one's skill at the
    // right, the chosen one's icon above).
    void drawCustomize(const Look& look)
    {
        const std::string heading = "CUSTOMIZATION";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const int right = SCREENWIDTH - 12 - kIconWidth - 6;
        drawText(look, 12, kListTop, "BOTS", look.gold);
        const std::string counted =
            std::to_string(bots_.size()) + " OF " + std::to_string(kMaxBots);
        drawText(look, right - textWidth(look, counted), kListTop, counted, look.grey);
        const int top = kListTop + kRowHeight;
        if (bots_.empty()) {
            drawText(look, 28, top, "NO BOTS YET", look.white);
            drawText(look, 28, top + kRowHeight,
                     button(PadGlyph::Triangle) + " MAKES ONE (A NAME, AN ICON, A SKILL)",
                     look.grey);
        }
        const int count = static_cast<int>(bots_.size());
        const int shown = kVisibleRows - 1;
        const int first = std::clamp(botRow_ - shown + 2, 0, std::max(0, count - shown));
        for (int r = 0; r < shown && first + r < count; ++r) {
            const int i = first + r;
            const BotProfile& bot = bots_[static_cast<std::size_t>(i)];
            const int y = top + r * kRowHeight;
            const bool selected = i == botRow_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            const std::string skill = kBotSkills[std::clamp(bot.skill, 0, 4)];
            const int skillX = right - textWidth(look, skill);
            drawText(look, skillX, y, skill, selected ? look.white : look.grey);
            drawText(look, 28, y, fit(look, bot.name, skillX - 8 - 28),
                     selected ? look.white : nullptr);
        }
        if (botRow_ < count)
            if (const auto* preview =
                    iconPreview(look, bots_[static_cast<std::size_t>(botRow_)].icon))
                drawPatch(*preview, SCREENWIDTH - 12 - kIconWidth, kListTop - 2, nullptr);
        std::string note = bots_.size() >= kMaxBots ? "AS MANY BOTS AS THERE CAN BE"
                                                    : "FOR HOST A GAME (SAVED IN BOTS.TXT)";
        if (deleteArmed_ >= 0 && deleteArmed_ < count)
            note = button(PadGlyph::Square) + " AGAIN DELETES " +
                   bots_[static_cast<std::size_t>(deleteArmed_)].name;
        drawFooter(look, {note,
                          deleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                          {{PadGlyph::Triangle, bots_.size() < kMaxBots ? "NEW BOT" : ""},
                           {PadGlyph::Square, count ? "DELETE" : ""},
                           {V_ConfirmButton(), count ? "EDIT" : ""},
                           {V_BackButton(), "BACK"}}});
    }

    // A bot made or changed: NAME, ICON (its picture above), SKILL, SAVE.
    void drawBotEdit(const Look& look)
    {
        const std::string heading = editingIndex_ < 0 ? "NEW BOT" : "EDIT BOT";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const int right = SCREENWIDTH - 12 - kIconWidth - 6;
        static const char* const kLabels[kEditRows] = {"NAME", "ICON", "SKILL", "SAVE"};
        for (int i = 0; i < kEditRows; ++i) {
            const int y = kListTop + i * kRowHeight;
            const bool selected = i == editRow_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, kLabels[i], selected ? look.white : nullptr);
            const int room = right - 28 - textWidth(look, kLabels[i]) - 12;
            if (i == kEditName) {
                const std::string name = fit(look, editing_.name, room - 14);
                drawText(look, right - 10 - textWidth(look, name), y, name,
                         selected ? look.white : look.grey);
                drawPencil(look, right - 9, y);
            } else if (i == kEditIcon || i == kEditSkill) {
                const std::string value =
                    fit(look,
                        "< " +
                            (i == kEditIcon
                                 ? iconName(look, editing_.icon)
                                 : std::string(kBotSkills[std::clamp(editing_.skill, 0, 4)])) +
                            " >",
                        room);
                drawText(look, right - textWidth(look, value), y, value,
                         selected ? look.white : look.grey);
            }
        }
        if (const auto* preview = iconPreview(look, editing_.icon))
            drawPatch(*preview, SCREENWIDTH - 12 - kIconWidth, kListTop - 2, nullptr);
        static const char* const kNotes[kEditRows] = {
            "THE OTHERS SEE IT", "A PNG FROM ICONS/, SHOWN IN GAMES",
            "UNLESS HOST A GAME'S BOT SKILL SETS ONE", ""};
        const bool changes = editRow_ == kEditIcon || editRow_ == kEditSkill;
        drawFooter(look, {editNote_.empty() ? std::string(kNotes[editRow_]) : editNote_,
                          editNote_.empty() ? Tone::Grey : Tone::Gold,
                          {{PadGlyph::LeftRight, changes ? "CHANGE" : ""},
                           {V_ConfirmButton(), editRow_ == kEditName   ? "EDIT"
                                               : editRow_ == kEditSave ? "SAVE"
                                                                       : ""},
                           {V_BackButton(), "BACK"}}});
    }

    // OPTIONS: MULTIPLAYER: YOUR NAME (typed: a pencil, no arrows), YOUR
    // ICON (its preview at the right); the ID under the name.
    void drawPlayer(const Look& look, const std::string& ok, const std::string& backKey,
                    const std::string& change)
    {
        const std::string heading = "MULTIPLAYER";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const int right = SCREENWIDTH - 12 - kIconWidth - 6;
        static const char* const kLabels[kPlayerRows] = {"YOUR NAME",  "YOUR ICON", "SERVERS",
                                                         "QUICK CHAT", "NET STATS", "WI-FI"};
        for (int i = 0; i < kPlayerRows; ++i) {
            const int y = kListTop + i * kRowHeight;
            const bool selected = i == player_;
            const char* label = kLabels[i];
            if (selected)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, label, selected ? look.white : nullptr);
            const int room = right - 28 - textWidth(look, label) - 12;
            if (i == 0) {
                const std::string name = fit(look, nameShown(), room - 14);
                const int x = right - 10 - textWidth(look, name);
                drawText(look, x, y, name, selected ? look.white : look.grey);
                drawPencil(look, right - 9, y);
            } else if (i == 1) {
                const std::string value =
                    fit(look, "< " + iconName(look, M_Settings().player_icon) + " >", room);
                drawText(look, right - textWidth(look, value), y, value,
                         selected ? look.white : look.grey);
            } else if (i == 2) {
                const std::size_t count = readServers().size();
                const std::string value = count ? std::to_string(count) + " SAVED" : "NONE YET";
                drawText(look, right - textWidth(look, value), y, value,
                         selected ? look.white : look.grey);
            } else if (i == 3) {
                const std::string value = std::to_string(M_QuickChat(false).size()) + " CO-OP, " +
                                          std::to_string(M_QuickChat(true).size()) + " DM";
                drawText(look, right - textWidth(look, value), y, value,
                         selected ? look.white : look.grey);
            } else if (i == 4) {
                const std::string value =
                    std::string("< ") + (M_Settings().net_stats ? "ON" : "OFF") + " >";
                drawText(look, right - textWidth(look, value), y, value,
                         selected ? look.white : look.grey);
            } else {
                const std::string remembered = upperCase(M_Settings().wifi_name);
                const std::string value = fit(look,
                                              std::string("< ") +
                                                  (M_Settings().wifi_ask ? "ASK"
                                                   : remembered.empty()  ? "AUTO"
                                                                         : "AUTO: " + remembered) +
                                                  " >",
                                              room);
                drawText(look, right - textWidth(look, value), y, value,
                         selected ? look.white : look.grey);
            }
        }
        if (const auto* preview = iconPreview(look, M_Settings().player_icon))
            drawPatch(*preview, SCREENWIDTH - 12 - kIconWidth, kListTop - 2, nullptr);
        static const char* const kNotes[kPlayerRows] = {"",
                                                        "A PNG FROM ICONS/, SHOWN IN GAMES",
                                                        "SERVERS YOU JOIN, BY NAME",
                                                        "YOUR MESSAGES, FOR CO-OP AND DEATHMATCH",
                                                        "PING AND PACKETS, TOP RIGHT, ONLINE",
                                                        ""};
        const std::string remembered = upperCase(M_Settings().wifi_name);
        const std::string note =
            player_ == 0 ? "OTHERS SEE IT. ID " + D_PlayerIdText()
            : player_ == 5
                ? (M_Settings().wifi_ask ? std::string("THE SYSTEM'S DIALOG EVERY TIME")
                   : remembered.empty()  ? std::string("THE NETWORK YOU USE NEXT, THEN NO DIALOG")
                                         : "CONNECTS TO " + remembered + ", NO DIALOG")
                : kNotes[player_];
        const bool changes = player_ == 1 || player_ == 4 || player_ == 5;
        drawFooter(look, {note,
                          Tone::Grey,
                          {{PadGlyph::LeftRight, changes ? "CHANGE" : ""},
                           {V_ConfirmButton(), player_ == 0   ? "EDIT"
                                               : player_ == 5 ? "CHOOSE"
                                               : changes      ? ""
                                                              : "OPEN"},
                           {V_BackButton(), "BACK"}}});
    }

    // A quick chat message on the keyboard (at most kQuickChatLength, as
    // the game's font has it); false if left, or empty.
    static bool editMessage(std::string& message)
    {
        std::string typed = message;
        if (!platform::input().editText("QUICK CHAT MESSAGE", typed, kQuickChatLength))
            return false;
        typed = D_CleanName(typed, kQuickChatLength);
        if (typed.empty())
            return false;
        message = typed;
        return true;
    }

    // The pad button that sends `key` in play (its glyph), "" if none.
    static std::string padButtonFor(int key)
    {
        for (int b = 0; b < platform::kPadButtonCount; ++b)
            if (M_Settings().pad_bindings[b] == key)
                return button(V_PadButtonGlyph(b));
        return {};
    }

    // HELP: its topics; or one, explained, Cross going to where it is set.
    void drawHelp(const Look& look)
    {
        static const char* const kTopics[kHelpTopics] = {"QUICK CHAT", "CONTROLS"};
        const std::string heading = helpOpen_ ? kTopics[help_] : "HELP";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        if (!helpOpen_) {
            static const char* const kAbout[kHelpTopics] = {
                "MESSAGES IN NETWORK GAMES: HOW, AND YOURS",
                "WHAT EACH BUTTON DOES, AND THE PRESETS"};
            for (int i = 0; i < kHelpTopics; ++i) {
                const int y = kListTop + i * kRowHeight;
                if (i == help_)
                    drawText(look, 18, y, ">", look.white);
                drawText(look, 28, y, kTopics[i], i == help_ ? look.white : nullptr);
            }
            drawFooter(look, {kAbout[help_],
                              Tone::Grey,
                              {{V_ConfirmButton(), "OPEN"}, {V_BackButton(), "BACK"}}});
            return;
        }
        std::vector<std::pair<std::string, const std::uint8_t*>> lines;
        if (help_ == kHelpQuickChat) {
            const std::string select = button(PadGlyph::Select);
            const std::string send = padButtonFor(M_Settings().key_use);
            const std::string name = D_PlayerName();
            lines = {
                {"IN A NETWORK GAME, HOLD " + select + ":", look.white},
                {"YOUR MESSAGES SHOW OVER THE GAME", look.grey},
                {button(PadGlyph::UpDown) + " CHOOSE ONE", look.grey},
                {(send.empty() ? std::string("USE") : send) + " SENDS IT (THE USE BUTTON)",
                 look.grey},
                {button(PadGlyph::Start) + " CLOSES THE LIST", look.grey},
                {"A TAP OF " + select + " STILL OPENS THE AUTOMAP", look.grey},
                {"", nullptr},
                {"THE OTHERS SEE IT WITH YOUR NAME:", look.white},
                {(name.empty() ? std::string("YOU") : name) + ": I'M OK.", look.gold},
                {"", nullptr},
                {"TWO LISTS, CO-OP AND DEATHMATCH,", look.white},
                {std::to_string(kQuickChatMessages) + " MESSAGES EACH, YOURS TO WRITE", look.grey},
            };
        } else {
            lines.emplace_back("STICK  MOVE (UP, DOWN), TURN (LEFT, RIGHT)", look.white);
            // (The face buttons in every screen's order, then L, R, START,
            // SELECT; the d-pad as the stick.)
            std::vector<int> order;
            for (int b = 4; b < platform::kPadButtonCount; ++b)
                order.push_back(b);
            std::stable_sort(order.begin(), order.end(), [](int a, int b) {
                return V_HintRank(V_ButtonChar(V_PadButtonGlyph(a))) <
                       V_HintRank(V_ButtonChar(V_PadButtonGlyph(b)));
            });
            for (const int b : order)
                lines.emplace_back(button(V_PadButtonGlyph(b)) + "  " +
                                       actionName(M_Settings().pad_bindings[b]),
                                   look.grey);
            lines.emplace_back(button(PadGlyph::Up) + button(PadGlyph::Down) +
                                   button(PadGlyph::Left) + button(PadGlyph::Right) +
                                   "  AS THE STICK (MOVE, TURN)",
                               look.grey);
            const int preset = presetOf(M_Settings().pad_bindings);
            lines.emplace_back("", nullptr);
            lines.emplace_back(std::string("PRESET: ") +
                                   (preset < 0 ? "CUSTOM (YOUR OWN)"
                                               : presets()[static_cast<std::size_t>(preset)].name),
                               look.gold);
        }
        int y = kListTop;
        for (const auto& [text, colour] : lines) {
            if (!text.empty())
                drawText(look, 28, y, fit(look, text, SCREENWIDTH - 40), colour);
            y += kRowHeight;
        }
        drawFooter(look,
                   {help_ == kHelpQuickChat ? "SET IN OPTIONS: MULTIPLAYER: QUICK CHAT"
                                            : "SET IN OPTIONS: KEY BINDINGS",
                    Tone::Grey,
                    {{V_ConfirmButton(), help_ == kHelpQuickChat ? "EDIT MESSAGES" : "CHANGE"},
                     {V_BackButton(), "BACK"}}});
    }

    // QUICK CHAT: the list (CO-OP or DEATHMATCH, L/R), its count of the
    // most; adding, editing, deleting (Square again).
    void drawQuickChat(const Look& look, const std::string& ok, const std::string& backKey)
    {
        const std::string heading = "QUICK CHAT";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        // The two lists as tabs, as the game list's.
        const char* const kLists[2] = {"CO-OP", "DEATHMATCH"};
        const int gap = 16;
        const int width = textWidth(look, kLists[0]) + gap + textWidth(look, kLists[1]);
        int x = (SCREENWIDTH - width) / 2;
        for (int l = 0; l < 2; ++l) {
            drawText(look, x, kTabsTop, kLists[l], l == chatList_ ? look.white : look.grey);
            if (l == chatList_)
                for (int ux = x; ux < x + textWidth(look, kLists[l]); ++ux)
                    screens[0][(kTabsTop + 9) * SCREENWIDTH + ux] = look.whiteIndex;
            x += textWidth(look, kLists[l]) + gap;
        }
        const byte* pal = look.playpal.data();
        V_DrawButton(4, kTabsTop, V_ButtonChar(PadGlyph::L), pal, true);
        V_DrawButton(SCREENWIDTH - 4 - 13, kTabsTop, V_ButtonChar(PadGlyph::R), pal, true);

        const std::vector<std::string>& list = M_QuickChat(chatList_ == 1);
        const int count = static_cast<int>(list.size());
        if (list.empty())
            drawText(look, 28, kListTop, "NONE: " + button(PadGlyph::Triangle) + " ADDS ONE",
                     look.grey);
        for (int i = 0; i < count; ++i) {
            const int y = kListTop + i * kRowHeight;
            const bool selected = i == chatRow_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, fit(look, list[static_cast<std::size_t>(i)], SCREENWIDTH - 40),
                     selected ? look.white : nullptr);
        }
        std::string note = std::to_string(count) + " OF " + std::to_string(kQuickChatMessages) +
                           ", SHOWN IN " + kLists[chatList_] + " GAMES";
        if (deleteArmed_ >= 0 && deleteArmed_ < count)
            note = button(PadGlyph::Square) + " AGAIN DELETES IT";
        else if (count >= static_cast<int>(kQuickChatMessages))
            note = "FULL: " + std::to_string(kQuickChatMessages) + " AT MOST";
        drawFooter(
            look, {note,
                   deleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                   {{PadGlyph::Triangle, count < static_cast<int>(kQuickChatMessages) ? "ADD" : ""},
                    {PadGlyph::Square, count ? "DELETE" : ""},
                    {V_ConfirmButton(), count ? "EDIT" : ""},
                    {V_BackButton(), "BACK"}}});
    }

    // SERVERS: name at the left, address at the right; the hints for
    // adding, editing and deleting (a deletion asks for Square again).
    // OPTIONS: MULTIPLAYER: WI-FI: the PSP's saved connections (its Network
    // Settings), by number; 0: ASK EVERY TIME (last).
    std::vector<int> wifiRows() const
    {
        std::vector<int> rows;
        for (std::size_t i = 0; i < wifiNames_.size(); ++i)
            if (!wifiNames_[i].empty())
                rows.push_back(static_cast<int>(i) + 1);
        rows.push_back(0);
        return rows;
    }

    void openWifi()
    {
        platform::Network* network = platform::network();
        wifiNames_ = network ? network->connectionNames() : std::vector<std::string>();
        screen_ = Screen::Wifi;
        wifiRow_ = 0;
        // (On the one in use.)
        const std::vector<int> rows = wifiRows();
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const bool inUse =
                rows[r] == 0
                    ? M_Settings().wifi_ask != 0
                    : !M_Settings().wifi_ask && wifiNames_[static_cast<std::size_t>(rows[r] - 1)] ==
                                                    M_Settings().wifi_name;
            if (inUse)
                wifiRow_ = static_cast<int>(r);
        }
    }

    void drawWifi(const Look& look, const std::string& ok, const std::string& backKey)
    {
        const std::string heading = "WI-FI";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const std::vector<int> rows = wifiRows();
        if (rows.size() == 1)
            drawText(look, 28, kListTop - kRowHeight, "NO SAVED CONNECTIONS ON THIS PSP",
                     look.gold);
        for (int r = 0; r < static_cast<int>(rows.size()) && r < kVisibleRows; ++r) {
            const int number = rows[static_cast<std::size_t>(r)];
            const int y = kListTop + r * kRowHeight + (number == 0 ? kRowHeight / 2 : 0);
            const bool selected = r == wifiRow_;
            const std::string name =
                number > 0 ? upperCase(wifiNames_[static_cast<std::size_t>(number - 1)])
                           : "ASK EVERY TIME";
            const bool inUse = number == 0 ? M_Settings().wifi_ask != 0
                                           : !M_Settings().wifi_ask &&
                                                 wifiNames_[static_cast<std::size_t>(number - 1)] ==
                                                     M_Settings().wifi_name;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            const std::string mark = inUse ? "IN USE" : "";
            const int markX = SCREENWIDTH - 12 - textWidth(look, mark);
            if (inUse)
                drawText(look, markX, y, mark, look.gold);
            drawText(look, 28, y, fit(look, name, markX - 8 - 28), selected ? look.white : nullptr);
        }
        const std::string remembered = upperCase(M_Settings().wifi_name);
        const std::string note =
            M_Settings().wifi_ask ? std::string("THE SYSTEM'S DIALOG EVERY TIME")
            : remembered.empty()  ? std::string("THE ONE CHOSEN NEXT IN THE DIALOG IS KEPT")
                                  : "CONNECTS TO " + remembered + ", NO DIALOG";
        drawFooter(look, {note,
                          Tone::Grey,
                          {{PadGlyph::Square, *M_Settings().wifi_name ? "FORGET" : ""},
                           {V_ConfirmButton(), "USE IT"},
                           {V_BackButton(), "BACK"}}});
    }

    void drawServers(const Look& look, const std::string& ok, const std::string& backKey)
    {
        const std::string heading = "SERVERS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        if (servers_.empty()) {
            drawText(look, 28, kListTop, "NO SERVERS YET", look.white);
            drawText(look, 28, kListTop + kRowHeight,
                     button(PadGlyph::Triangle) + " ADDS ONE (A NAME, AN ADDRESS)", look.grey);
        }
        const int count = static_cast<int>(servers_.size());
        const int top =
            std::clamp(serverRow_ - kVisibleRows + 2, 0, std::max(0, count - kVisibleRows));
        for (int r = 0; r < kVisibleRows && top + r < count; ++r) {
            const int i = top + r;
            const Server& server = servers_[static_cast<std::size_t>(i)];
            const int y = kListTop + r * kRowHeight;
            const bool selected = i == serverRow_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            const std::string address = fit(look, server.address, 130);
            const int addressX = SCREENWIDTH - 12 - textWidth(look, address);
            drawText(look, addressX, y, address, look.grey);
            drawText(look, 28, y, fit(look, server.name, addressX - 8 - 28),
                     selected ? look.white : nullptr);
        }
        std::string note = "SAVED ON THE MEMORY STICK (SERVERS.TXT)";
        if (deleteArmed_ >= 0 && deleteArmed_ < count)
            note = button(PadGlyph::Square) + " AGAIN DELETES " +
                   servers_[static_cast<std::size_t>(deleteArmed_)].name;
        drawFooter(look, {note,
                          deleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                          {{PadGlyph::Triangle, "ADD"},
                           {PadGlyph::Square, count ? "DELETE" : ""},
                           {V_ConfirmButton(), count ? "EDIT" : ""},
                           {V_BackButton(), "BACK"}}});
    }

    // GAME DETAILS: what the chosen entry is made of, and whether it plays.
    void drawGameDetails(const Look& look, const std::string& backKey)
    {
        const CatalogEntry& e = entry();
        // Its pages, L/R: the one shown gold and underlined.
        static constexpr const char* kPages[] = {"GAME DETAILS", "LEVELS FINISHED"};
        constexpr int kPageGap = 24;
        int x =
            (SCREENWIDTH - textWidth(look, kPages[0]) - kPageGap - textWidth(look, kPages[1])) / 2;
        for (int page = 0; page < 2; ++page) {
            const bool shown = page == detailsPage_;
            const int width = textWidth(look, kPages[page]);
            drawText(look, x, 6, kPages[page], shown ? look.gold : look.grey);
            if (shown)
                for (int ux = x; ux < x + width; ++ux)
                    screens[0][(6 + 9) * SCREENWIDTH + ux] = look.whiteIndex;
            x += width + kPageGap;
        }
        const byte* pal = look.playpal.data();
        const int shoulder = V_ButtonAdvance(V_ButtonChar(PadGlyph::L), true) - 1;
        V_DrawButton(4, 6, V_ButtonChar(PadGlyph::L), pal, true);
        V_DrawButton(SCREENWIDTH - 4 - shoulder, 6, V_ButtonChar(PadGlyph::R), pal, true);
        const std::string title = fit(look, e.title, SCREENWIDTH - 24);
        drawText(look, (SCREENWIDTH - textWidth(look, title)) / 2, kTabsTop, title, look.white);
        if (detailsPage_ == 1) {
            drawLevelsFinished(look, e);
            return;
        }

        const std::string& dataDir = platform::fileSystem().dataDirectory();
        auto shortPath = [&dataDir](const std::string& path) {
            return path.compare(0, dataDir.size(), dataDir) == 0 ? path.substr(dataDir.size())
                                                                 : path;
        };
        auto list = [&shortPath](const std::vector<std::string>& paths) {
            std::string text;
            for (const std::string& path : paths) {
                std::string name = shortPath(path);
                name = name.substr(name.find_last_of('/') + 1);
                text += (text.empty() ? "" : ", ") + name;
            }
            return text;
        };
        char map[16];
        if (e.mode == commercial)
            std::snprintf(map, sizeof(map), "MAP%02d", e.firstMap);
        else
            std::snprintf(map, sizeof(map), "E%dM%d", e.firstEpisode, e.firstMap);

        std::vector<std::pair<const char*, std::string>> rows;
        if (!e.version.empty())
            rows.emplace_back("VERSION", e.version);
        // (ABOUT: what it runs on, its version: not the file's name again)
        if (!e.detail.empty() && strcasecmp(e.detail.c_str(), list({e.iwad}).c_str()) != 0)
            rows.emplace_back("ABOUT", e.detail);
        if (!e.iwad.empty())
            rows.emplace_back("GAME FILE", shortPath(e.iwad));
        if (!e.files.empty())
            rows.emplace_back("MOD FILES", list(e.files));
        if (!e.dehFiles.empty())
            rows.emplace_back("PATCHES", list(e.dehFiles));
        rows.emplace_back("STATUS", e.needs             ? D_DescribeNeeds(e.needs)
                                    : e.key == playing_ ? "CURRENTLY PLAYING"
                                                        : "READY TO PLAY");
        // (What starting it and its levels kept, to load faster: D_Cache.)
        char cached[40] = "NOTHING";
        if (cacheBytes_ > 0)
            std::snprintf(cached, sizeof cached, "%.1f MB",
                          static_cast<double>(cacheBytes_) / (1024.0 * 1024.0));
        if (cacheBytes_ > 0 && cacheLevels_ > 0)
            std::snprintf(cached + std::strlen(cached), sizeof cached - std::strlen(cached),
                          ", %d LEVEL%s", cacheLevels_, cacheLevels_ == 1 ? "" : "S");
        rows.emplace_back("CACHE", cached);
        int y = kListTop;
        for (const auto& [label, value] : rows) {
            drawText(look, 28, y, label, nullptr);
            const int x = 28 + 80;
            const bool warn = e.needs && std::string(label) == "STATUS";
            drawText(look, x, y, fit(look, value, SCREENWIDTH - 12 - x),
                     warn ? look.gold : look.white);
            y += kRowHeight;
        }
        // How PLAY starts it: chosen here, played from here only.
        std::string startNote;
        if (!e.needs) {
            y += kRowHeight / 2;
            const std::vector<StartRow> starts = startRows();
            // (The values past the longest label: ALL WEAPONS is wider
            // than the column above.)
            int x = 28 + 80;
            for (const char* label : kStartLabels)
                x = std::max(x, 28 + textWidth(look, label) + 8);
            for (int i = 0; i < static_cast<int>(starts.size()); ++i) {
                const StartRow row = starts[static_cast<std::size_t>(i)];
                const bool selected = i == startRow_;
                if (selected)
                    drawText(look, 18, y, ">", look.white);
                drawText(look, 28, y, kStartLabels[row], selected ? look.white : nullptr);
                drawText(look, x, y,
                         fit(look, "< " + startValue(e, row) + " >", SCREENWIDTH - 12 - x),
                         selected ? look.white : look.grey);
                y += kRowHeight;
            }
            const StartRow row = starts[static_cast<std::size_t>(startRow_)];
            startNote = row == kStartLevel && start_.level == 0
                            ? std::string("NEW GAME STARTS ON ") + map
                        : row == kStartLevel || row == kStartSkill
                            ? "STARTS THERE AT ONCE (PLAYED FROM HERE)"
                            : "CHEATS: PLAYED FROM HERE, ALONE";
        }
        const std::string note = preparing_ ? "STARTING TO MAKE THE CACHE..." : startNote;
        drawFooter(look, {note,
                          preparing_ ? Tone::Gold : Tone::Grey,
                          // (No CHANGE: the footer has no room, and the
                          // values' < > say it.)
                          {{PadGlyph::Square, e.needs ? "" : "HOST"},
                           {PadGlyph::Triangle, e.needs ? "" : "CACHE"},
                           {V_BackButton(), "BACK"},
                           {PadGlyph::Start, e.needs ? "" : "PLAY"}}});
    }

    // GAME DETAILS' LEVELS FINISHED: each skill's count, and the levels of
    // the one chosen (finished white, the others grey). Only a game played
    // fairly counts them (g_game: from NEW GAME, no level chosen, no cheat).
    void drawLevelsFinished(const Look& look, const CatalogEntry& e)
    {
        const auto total = static_cast<int>(e.maps.size());
        auto finishedOf = [this, &e](int skill) {
            const auto& done = finished_[static_cast<std::size_t>(skill)];
            return static_cast<int>(
                std::count_if(e.maps.begin(), e.maps.end(), [&done](const std::string& m) {
                    return std::find(done.begin(), done.end(), m) != done.end();
                }));
        };
        int valueX = 28 + 80;
        for (const char* name : kSkillNames)
            valueX = std::max(valueX, 28 + textWidth(look, name) + 12);
        int y = kListTop;
        for (int skill = 0; skill < kRecordSkills; ++skill) {
            const bool selected = skill == finishedSkill_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, kSkillNames[skill], selected ? look.white : nullptr);
            const int done = finishedOf(skill);
            const std::string value = done == 0 ? "NONE"
                                      : done == total
                                          ? "ALL " + std::to_string(total)
                                          : std::to_string(done) + " OF " + std::to_string(total);
            drawText(look, valueX, y, value,
                     done == total && total > 0 ? look.gold
                     : selected                 ? look.white
                                                : look.grey);
            y += kRowHeight;
        }
        // The chosen skill's levels: a row an episode ("E1" and its maps'
        // numbers), or eight a row ("MAP" and theirs).
        y += kRowHeight / 2;
        const auto& done = finished_[static_cast<std::size_t>(finishedSkill_)];
        const bool episodes = !e.maps.empty() && e.maps.front()[0] == 'E';
        const int columns = episodes ? 9 : 8;
        const int labelWidth = textWidth(look, episodes ? "E9" : "MAP") + 10;
        const int stride = (SCREENWIDTH - 2 * 28 - labelWidth) / columns;
        int column = columns;
        char episode = 0;
        for (const std::string& map : e.maps) {
            const bool newEpisode = episodes && map[1] != episode;
            if (column == columns || newEpisode) {
                if (episode)
                    y += kRowHeight;
                column = 0;
                if (y > kFooterTop - kRowHeight)
                    break; // (more than fit)
                drawText(look, 28, y, episodes ? map.substr(0, 2) : "MAP", nullptr);
            }
            episode = map[1];
            const bool finished = std::find(done.begin(), done.end(), map) != done.end();
            drawText(look, 28 + labelWidth + column * stride, y, map.substr(3),
                     finished ? look.white : look.grey);
            ++column;
        }
        if (e.maps.empty())
            drawText(look, 28, y, "NO LEVELS", look.grey);
        drawFooter(look, {"LEVEL SELECT AND CHEATS DO NOT COUNT",
                          Tone::Grey,
                          {{V_ConfirmButton(), e.needs ? "" : "PLAY"}, {V_BackButton(), "BACK"}}});
    }

    // GAME DETAILS' rows choosing how PLAY starts the game (SKILL only
    // with a level chosen: from the title screen, NEW GAME asks).
    std::vector<StartRow> startRows() const
    {
        if (start_.level == 0)
            return {kStartLevel, kStartGod, kStartArsenal, kStartAmmo, kStartNoclip};
        return {kStartLevel, kStartSkill, kStartGod, kStartArsenal, kStartAmmo, kStartNoclip};
    }

    // The levels LEVEL goes through after TITLE SCREEN (0): as HOST A GAME's.
    int startLevels(const CatalogEntry& e) const
    {
        return e.mode == commercial ? 32 : lastEpisode(e) * 9;
    }

    void changeStart(StartRow row, int turn)
    {
        const CatalogEntry& e = entry();
        switch (row) {
        case kStartLevel: {
            // From TITLE SCREEN, the level NEW GAME starts on first.
            const int count = startLevels(e) + 1;
            const int first =
                e.mode == commercial ? e.firstMap : (e.firstEpisode - 1) * 9 + e.firstMap;
            start_.level = start_.level == 0 && turn > 0
                               ? std::clamp(first, 1, count - 1)
                               : ((start_.level + turn) % count + count) % count;
            break;
        }
        case kStartSkill:
            start_.skill = ((start_.skill + turn) % 5 + 5) % 5;
            break;
        case kStartGod:
            start_.god = !start_.god;
            break;
        case kStartArsenal:
            start_.arsenal = !start_.arsenal;
            break;
        case kStartAmmo:
            start_.ammo = !start_.ammo;
            break;
        case kStartNoclip:
            start_.noclip = !start_.noclip;
            break;
        }
    }

    std::string startValue(const CatalogEntry& e, StartRow row) const
    {
        char name[16];
        switch (row) {
        case kStartLevel:
            if (start_.level == 0)
                return "TITLE SCREEN";
            if (e.mode == commercial)
                std::snprintf(name, sizeof(name), "MAP%02d", start_.level);
            else
                std::snprintf(name, sizeof(name), "E%dM%d", (start_.level - 1) / 9 + 1,
                              (start_.level - 1) % 9 + 1);
            return name;
        case kStartSkill:
            return kSkillNames[start_.skill];
        case kStartGod:
            return start_.god ? "ON" : "OFF";
        case kStartArsenal:
            return start_.arsenal ? "ON" : "OFF";
        case kStartAmmo:
            return start_.ammo ? "ON" : "OFF";
        case kStartNoclip:
            return start_.noclip ? "ON" : "OFF";
        }
        return "";
    }

    // The game's arguments for GAME DETAILS' PLAY (d_main): the level, at
    // once, and the cheats.
    std::vector<std::string> startArguments(const CatalogEntry& e) const
    {
        std::vector<std::string> args;
        if (start_.level > 0) {
            args.insert(args.end(), {"-skill", std::to_string(start_.skill + 1), "-warp"});
            if (e.mode == commercial) {
                args.push_back(std::to_string(start_.level));
            } else {
                args.push_back(std::to_string((start_.level - 1) / 9 + 1));
                args.push_back(std::to_string((start_.level - 1) % 9 + 1));
            }
        }
        if (start_.god)
            args.emplace_back("-iddqd");
        if (start_.arsenal)
            args.emplace_back("-idkfa");
        if (start_.ammo)
            args.emplace_back("-infiniteammo");
        if (start_.noclip)
            args.emplace_back("-idclip");
        return args;
    }

    // Its folder in the cache (as d_iwad.cpp names it when it starts).
    static std::string cacheName(const CatalogEntry& e)
    {
        return e.saveId.empty() ? e.title : e.saveId;
    }

    // A game in the catalog by its key (nullptr: gone).
    const CatalogEntry* findEntry(const std::string& key) const
    {
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (e->key == key)
                    return e;
        return nullptr;
    }

    // CACHE (GAME DETAILS): the game started to make its cache (d_prepare.h),
    // and back here after.
    const CatalogEntry& prepare(const CatalogEntry* chosen)
    {
        netArgs_ = {"-precache"};
        I_Printf("launcher: preparing the cache of %s\n", chosen->title.c_str());
        I_FlushLog(); // (on the Memory Stick before the game starts: if it stops, seen)
        sound("DSPISTOL");
        preparing_ = true;
        draw(chosen);
        platform::video().present(screens[0]);
        AT_Frame();
        return *chosen;
    }

    // CACHE: LIMIT's choices (MB; 0: none).
    void turnCacheLimit(int turn)
    {
        static constexpr int kLimits[] = {64, 128, 256, 512, 1024, 2048, 0};
        constexpr int count = static_cast<int>(std::size(kLimits));
        int at = 0;
        while (at < count && kLimits[at] != M_Settings().cache_limit_mb)
            ++at;
        at = at == count ? 2 : (at + turn + count) % count;
        M_EditSettings().cache_limit_mb = kLimits[at];
    }

    static std::string megabytes(std::int64_t bytes)
    {
        char text[24];
        std::snprintf(text, sizeof text, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
        return text;
    }

    // OPTIONS: CACHE.
    void drawCache(const Look& look)
    {
        const std::string heading = "CACHE";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const int right = SCREENWIDTH - 12;
        int y = kListTop;
        drawText(look, 28, y, "IN USE", nullptr);
        const std::string used = megabytes(cacheBytes_);
        drawText(look, right - textWidth(look, used), y, used, look.white);
        y += kRowHeight * 3 / 2;
        const int limit = M_Settings().cache_limit_mb;
        const std::string rows[kCacheRows][2] = {
            {"LIMIT",
             "< " + (limit > 0 ? std::to_string(limit) + " MB" : std::string("NONE")) + " >"},
            {"CACHE ALL GAMES", ""},
        };
        for (int i = 0; i < kCacheRows; ++i) {
            const bool selected = i == cacheRow_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, rows[i][0], selected ? look.white : nullptr);
            drawText(look, right - textWidth(look, rows[i][1]), y, rows[i][1],
                     selected ? look.white : look.grey);
            y += kRowHeight;
        }
        static const char* const kNotes[kCacheRows] = {
            "THE MOST IT TAKES (THE OLDEST LET GO)",
            "EVERY GAME'S LEVELS, ONE AFTER ANOTHER",
        };
        const std::string note = preparing_ ? "STARTING TO MAKE THE CACHE..." : kNotes[cacheRow_];
        drawFooter(look, {note,
                          preparing_ ? Tone::Gold : Tone::Grey,
                          {{PadGlyph::LeftRight, cacheRow_ == kCacheLimit ? "CHANGE" : ""},
                           {V_ConfirmButton(), cacheRow_ == kCachePrepareAll ? "START" : ""},
                           {V_BackButton(), "BACK"}}});
    }

    static std::string foundMap(const NetGameInfo& info)
    {
        char map[16];
        if (info.episode == 0)
            std::snprintf(map, sizeof(map), "MAP%02d", info.map);
        else
            std::snprintf(map, sizeof(map), "E%dM%d", info.episode, info.map);
        return map;
    }

    // DETAILS: one found game, all there is to know; Start joins it.
    void drawDetails(const Look& look, const std::string& backKey)
    {
        const std::string heading = "GAME DETAILS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const NetFound* g = detailsGame();
        if (!g) {
            drawText(look, 28, kListTop, "THIS GAME IS NO LONGER WAITING", look.gold);
            drawText(look, 28, kListTop + kRowHeight, "(IT STARTED, OR ITS HOST LEFT)", look.grey);
            drawFooter(look, {"", Tone::Grey, {{V_BackButton(), "BACK"}}});
            return;
        }
        const CatalogEntry* mine = entryForFound(*g);
        const std::string title = fit(look, g->info.title, SCREENWIDTH - 24);
        drawText(look, (SCREENWIDTH - textWidth(look, title)) / 2, kTabsTop, title, look.white);
        // A Chocolate Doom server says only which game: its host sets the
        // rest as the game starts.
        const std::string setByHost = "SET BY ITS HOST";
        const std::string where = g->address.empty() ? "NEARBY (AD-HOC)" : g->address;
        const std::pair<const char*, std::string> rows[] = {
            {"YOUR GAME",
             mine ? mine->title + (mine->version.empty() ? "" : " (" + mine->version + ")")
                  : "NOT INSTALLED"},
            {"MODE", g->chocolate ? setByHost : kModeNames[std::clamp(g->info.mode, 0, 2)]},
            {"SKILL", g->chocolate ? setByHost : kSkillNames[std::clamp(g->info.skill, 0, 4)]},
            {"START MAP", g->chocolate ? setByHost : foundMap(g->info)},
            {"SAVED GAME", g->chocolate    ? setByHost
                           : g->info.saved ? "CONTINUES \"" + upperCase(g->info.savedName) + "\""
                                           : "NEW GAME"},
            {"PLAYERS", std::to_string(g->joined) + " OF UP TO " + std::to_string(g->players)},
            {"HOST", g->chocolate
                         ? upperCase(g->version) + ", " + where
                         : (g->info.host.empty() ? std::string() : g->info.host + ", ") + where},
            {"PING", g->ping > 0 ? std::to_string(g->ping) + " MS" : "-"},
        };
        int y = kListTop;
        for (const auto& [label, value] : rows) {
            drawText(look, 28, y, label, nullptr);
            const int x = 28 + 80;
            drawText(look, x, y, fit(look, value, SCREENWIDTH - 12 - x),
                     !mine && std::string(label) == "YOUR GAME" ? nullptr : look.white);
            y += kRowHeight;
        }
        const bool risky = mine && !playsOriginalRules(*g);
        const std::string note =
            !savedNote_.empty()                 ? savedNote_
            : g->chocolate && !g->protocolKnown ? "TOO OLD TO JOIN (BEFORE CHOCOLATE DOOM 3.0)"
            : risky ? "MAY GO OUT OF SYNC: " + portOf(*g) + " PLAYS ITS OWN RULES"
            : mine  ? "YOU HAVE THIS GAME"
                    : "NOT INSTALLED HERE: CANNOT BE JOINED";
        const bool canStart = mine != nullptr || emptyServer(*g);
        drawFooter(look, {note,
                          (mine && !risky) || !savedNote_.empty() ? Tone::Grey : Tone::Warn,
                          {{PadGlyph::Square, g->address.empty() ? "" : "SAVE SERVER"},
                           {V_BackButton(), "BACK"},
                           {PadGlyph::Start, "PLAY", {}, !canStart}}});
    }

    void drawFound(const Look& look, const std::string& ok, const std::string& backKey)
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
            filters += " (" + std::to_string(found_.size()) + " OF " +
                       std::to_string(allFound_.size()) + ")";
            drawText(look, (SCREENWIDTH - textWidth(look, filters)) / 2, kListTop, filters,
                     look.grey);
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
            drawFooter(look, {searchState, searching_ ? Tone::Grey : Tone::Gold,
                              onlineHints(false, false)});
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
                     fit(look, address, kColPingEnd - textWidth(look, ping) - 6 - kColAddress),
                     plain);
            const int rightX = kColAddress;
            // (A Chocolate Doom server by its name; ours by the game, and
            // SAVE: first when it continues a saved game.)
            const std::string title =
                g.chocolate
                    ? g.info.title // (empty: PLAYERS 0/n, START PLAY)
                    : std::string(g.info.saved ? "SAVE: " : "") +
                          (mine ? mine->title +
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

    // FILTER: a panel over the internet's list.
    void drawFilter(const Look& look)
    {
        const int kLeft = (SCREENWIDTH - 240) / 2, kRight = kLeft + 240;
        constexpr int kTop = 56, kBottom = 140;
        const std::uint8_t* dark = &look.colormap[28 * 256];
        for (int y = kTop; y < kBottom; ++y)
            for (int x = kLeft; x < kRight; ++x) {
                std::uint8_t& p = screens[0][y * SCREENWIDTH + x];
                p = y == kTop || y == kBottom - 1 || x == kLeft || x == kRight - 1 ? look.whiteIndex
                                                                                   : dark[p];
            }
        const std::string title = "FILTER";
        drawText(look, (SCREENWIDTH - textWidth(look, title)) / 2, kTop + 6, title, look.gold);
        const std::pair<const char*, std::string> rows[] = {
            {"PLAYERS", kPlayersNames[foundPlayers()]},
            {"GAMES", kGamesNames[foundGames()]},
            {"MOST LAG", pingName(foundPing())},
        };
        int y = kTop + 22;
        for (int i = 0; i < 3; ++i, y += kRowHeight) {
            const bool selected = i == filterRow_;
            if (selected)
                drawText(look, kLeft + 6, y, ">", look.white);
            drawText(look, kLeft + 16, y, rows[i].first, selected ? look.white : nullptr);
            const std::string value = "< " + rows[i].second + " >";
            drawText(look, kRight - 10 - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        }
        const std::string what =
            std::to_string(found_.size()) + " OF " + std::to_string(allFound_.size()) + " SHOWN";
        drawText(look, (SCREENWIDTH - textWidth(look, what)) / 2, kBottom - 14, what, look.grey);
        drawFooter(look, {"",
                          Tone::Grey,
                          {{PadGlyph::UpDown, "CHOOSE"},
                           {PadGlyph::LeftRight, "CHANGE"},
                           {PadGlyph::Cross, "DONE"}}});
    }

    // found_: those of allFound_ the filter shows. (The row chosen stays on
    // its game as others come and go, or the filter changes.)
    void refilter()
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

    // OPTIONS, or its KEY BINDINGS or SETTINGS.
    void drawSettings(const Look& look)
    {
        // Darker behind the text than the list's background.
        const std::uint8_t* dark = &look.colormap[20 * 256];
        for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i)
            screens[0][i] = dark[screens[0][i]];
        const std::string ok = button(V_ConfirmButton());
        const std::string backKey = button(V_BackButton());
        const std::string change = button(PadGlyph::LeftRight);
        if (screen_ == Screen::Multiplayer) {
            drawMultiplayer(look, ok, backKey);
            return;
        }
        if (screen_ == Screen::Found) {
            drawFound(look, ok, backKey);
            return;
        }
        if (screen_ == Screen::GameDetails) {
            drawGameDetails(look, backKey);
            return;
        }
        if (screen_ == Screen::Cache) {
            drawCache(look);
            return;
        }
        if (screen_ == Screen::Options) {
            const std::string heading = "OPTIONS";
            drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
            static const char* const kOptions[kOptionCount] = {
                "KEY BINDINGS", "SETTINGS", "MULTIPLAYER", "CUSTOMIZATION", "CACHE", "HELP"};
            for (int i = 0; i < kOptionCount; ++i) {
                const int y = kListTop + i * kRowHeight;
                if (i == option_)
                    drawText(look, 18, y, ">", look.white);
                drawText(look, 28, y, kOptions[i], i == option_ ? look.white : nullptr);
            }
            drawFooter(look,
                       {"", Tone::Grey, {{V_ConfirmButton(), "OPEN"}, {V_BackButton(), "BACK"}}});
            return;
        }
        if (screen_ == Screen::Settings) {
            const std::string heading = "SETTINGS";
            drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
            static const char* const kScreens[] = {"FULL", "4:3", "WIDE"};
            const std::string rows[kSettingRows][2] = {
                {"SCREEN", kScreens[std::clamp(M_Settings().video_keep_aspect, 0, 2)]},
                {"SMOOTHING", M_Settings().video_smooth ? "ON" : "OFF"},
                {"MUSIC", M_Settings().launcher_music ? "ON" : "OFF"},
                {"MUSIC FROM", musicName()},
                {"SONG", songName()},
                {"SOUNDS", M_Settings().launcher_sounds ? "ON" : "OFF"},
                {"FONT", fontName()},
                {"DEBUG OPTIONS", M_Settings().debug_options ? "ON" : "OFF"},
                {"LOGGING", M_Settings().debug_logging ? "ON" : "OFF"},
            };
            // In sections, as the list's groups: a heading, its rows, a gap.
            struct Section
            {
                const char* title;
                int first, last;
            };
            static const Section kSections[] = {
                {"GRAPHICS", kSettingScreen, kSettingSmooth},
                {"LAUNCHER", kSettingMusicOn, kSettingFont},
                {"DEBUG", kSettingDebug, kSettingLogging},
            };
            int y = kListTop;
            for (const Section& section : kSections) {
                drawText(look, 12, y, section.title, look.gold);
                y += kRowHeight;
                for (int i = section.first; i <= section.last; ++i) {
                    const bool selected = i == setting_;
                    if (selected)
                        drawText(look, 18, y, ">", look.white);
                    drawText(look, 28, y, rows[i][0], selected ? look.white : nullptr);
                    const int right = SCREENWIDTH - 12;
                    const std::string value = fit(look, "< " + rows[i][1] + " >",
                                                  right - 28 - textWidth(look, rows[i][0]) - 12);
                    drawText(look, right - textWidth(look, value), y, value,
                             selected ? look.white : look.grey);
                    y += kRowHeight;
                }
                y += kRowHeight / 2; // (between sections)
            }
            static const char* const kNotes[kSettingRows] = {
                "WIDE FILLS THE SCREEN, 4:3 AS MADE, FULL STRETCHED",
                "SOFTER PIXELS AS THE PICTURE IS SCALED UP",
                "MUSIC IN THE LAUNCHER: ON OR OFF",
                "A WAD YOU HAVE WITH SONGS (EACH SET ONCE)",
                "THAT WAD'S SONGS: CHANGING ONE PLAYS IT",
                "DOOM'S MENU SOUNDS AS YOU MOVE AND CHOOSE",
                "THE LAUNCHER'S LETTERS (EACH FONT ONCE)",
                "FPS COUNTER AND HW TEST IN GAME MENUS",
                "WRITES DOOM.LOG, TO FIND PROBLEMS",
            };
            drawFooter(look, {kNotes[setting_],
                              Tone::Grey,
                              {{PadGlyph::LeftRight, "CHANGE"}, {V_BackButton(), "BACK"}}});
            return;
        }
        if (screen_ == Screen::Player) {
            drawPlayer(look, ok, backKey, change);
            return;
        }
        if (screen_ == Screen::Servers) {
            drawServers(look, ok, backKey);
            return;
        }
        if (screen_ == Screen::Wifi) {
            drawWifi(look, ok, backKey);
            return;
        }
        if (screen_ == Screen::Customize) {
            drawCustomize(look);
            return;
        }
        if (screen_ == Screen::BotEdit) {
            drawBotEdit(look);
            return;
        }
        if (screen_ == Screen::QuickChat) {
            drawQuickChat(look, ok, backKey);
            return;
        }
        if (screen_ == Screen::Help) {
            drawHelp(look);
            return;
        }
        const std::string heading = "KEY BINDINGS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        constexpr int kTop = 20;
        constexpr int kStep = 11;
        // PRESET: the one the buttons are, else CUSTOM.
        const int preset = presetOf(M_Settings().pad_bindings);
        {
            const bool selected = binding_ == 0;
            if (selected)
                drawText(look, 18, kTop, ">", look.white);
            drawText(look, 28, kTop, "PRESET", selected ? look.white : nullptr);
            const std::string shown =
                std::string("< ") +
                (preset < 0 ? "CUSTOM" : presets()[static_cast<std::size_t>(preset)].name) + " >";
            drawText(look, SCREENWIDTH - 12 - textWidth(look, shown), kTop, shown,
                     selected ? look.white : look.gold);
        }
        for (int b = 0; b < platform::kPadButtonCount; ++b) {
            const int y = kTop + (b + 1) * kStep;
            const bool selected = b + 1 == binding_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            const bool fixed = b == kFixedButton;
            // The button, then its name the same gap after it (START and
            // SELECT are wider than the others).
            const std::string glyph = button(V_PadButtonGlyph(b));
            drawText(look, 28, y, glyph, nullptr);
            drawText(look, 28 + textWidth(look, glyph) + 4, y, kButtonNames[b],
                     fixed      ? look.grey
                     : selected ? look.white
                                : nullptr);
            const std::string action = actionName(M_Settings().pad_bindings[b]);
            const std::string shown = fixed ? action : "< " + action + " >";
            drawText(look, SCREENWIDTH - 12 - textWidth(look, shown), y, shown,
                     fixed      ? look.grey
                     : selected ? look.white
                                : look.grey);
        }
        const bool fixedRow = binding_ - 1 == kFixedButton;
        drawFooter(look,
                   {preset < 0 ? std::string("YOUR OWN: A PRESET REPLACES THEM ALL")
                               : presets()[static_cast<std::size_t>(preset)].about,
                    Tone::Grey,
                    {{PadGlyph::LeftRight, fixedRow ? "" : "CHANGE"}, {V_BackButton(), "BACK"}}});
    }

    // The list; with `loading`, a notice over it that the game is loading.
    void draw(const CatalogEntry* loading)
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
            const std::string version =
                loading->version.empty() ? "" : " (" + loading->version + ")";
            const std::string text = fit(*look, "LOADING " + loading->title + version + "...", 300);
            drawText(*look, (SCREENWIDTH - textWidth(*look, text)) / 2, 96, text, look->white);
        }
    }

    struct NetSetup
    {
        bool host = true;
        bool wifi = false;    // or local wireless
        bool offline = false; // hosting: no network, the bots the others
        bool listed = false;  // hosting over Wi-Fi: on the master server (off: not asked)
        int address = 0;      // joining over Wi-Fi: 0 finds one, n the n-th address typed
        int players = 4;      // the most
        int mode = 0;         // co-op, deathmatch, altdeath
        int skill = 2;        // HURT ME PLENTY
        int episode = 1;
        int map = 1;
        // OFFLINE: the bot in each other player's place (0 none, n the n-th
        // made: CUSTOMIZATION), and how well they play: -1 each its own,
        // else all at one (0 EASY .. 4 NIGHTMARE).
        int bots[MAXPLAYERS] = {};
        int botSkill = -1;
        int save = -1; // hosting: -1 a new game, else the save slot continued
    };
    NetSetup net_;
    int netRow_ = 0;
    std::array<SavedSlot, SAVESLOTS> saves_{}; // HOST A GAME's START: the entry's
    std::string savesOf_;                      // (its save ID)
    bool savesScanned_ = false;
    static constexpr std::size_t kMaxServers = 32;
    static constexpr std::size_t kMaxServerName = 24;
    std::vector<Server> servers_;        // SERVERS (servers.txt), the last used first
    int serverRow_ = 0;                  // SERVERS' row
    std::vector<std::string> wifiNames_; // WI-FI: the saved connections, by number
    int wifiRow_ = 0;
    int deleteArmed_ = -1;        // the row Square was pressed on once (again deletes)
    std::string savedNote_;       // GAME DETAILS: what Square saved
    std::int64_t cacheBytes_ = 0; // GAME DETAILS: what its cache holds
    int cacheLevels_ = 0;         // and how many levels' geometry
    bool preparing_ = false;      // CACHE chosen (the game starting)
    // GAME DETAILS: how PLAY starts the game (for the game it was chosen
    // for; not kept: each launch starts at the title screen, no cheats).
    struct StartSetup
    {
        std::string key; // the game's (CatalogEntry::key)
        int level = 0;   // 0: the title screen; else MAPnn, or (episode-1)*9+map
        int skill = 2;   // HURT ME PLENTY
        bool god = false;
        bool arsenal = false;
        bool ammo = false; // INFINITE AMMO
        bool noclip = false;
    };
    StartSetup start_;
    int startRow_ = 0;
    // GAME DETAILS' pages (L/R): DETAILS, LEVELS FINISHED (d_records: the
    // game's levels finished at each skill, read as it opens).
    int detailsPage_ = 0;
    int finishedSkill_ = 2; // the skill whose levels are shown (HURT ME PLENTY)
    std::array<std::vector<std::string>, kRecordSkills> finished_;
    // CACHE's rows.
    static constexpr int kCacheLimit = 0, kCachePrepareAll = 1, kCacheRows = 2;
    int cacheRow_ = 0;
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
    // KEY BINDINGS, SETTINGS, MULTIPLAYER, CUSTOMIZATION, CACHE, HELP
    static constexpr int kOptionCount = 6;
    // HELP's topics: QUICK CHAT, CONTROLS; helpOpen_: one shown; fromHelp_:
    // its Cross went to where it is set up (back comes to HELP again).
    static constexpr int kHelpQuickChat = 0, kHelpControls = 1, kHelpTopics = 2;
    int help_ = 0;
    bool helpOpen_ = false;
    bool fromHelp_ = false;
    // MULTIPLAYER's rows: YOUR NAME, YOUR ICON, SERVERS, QUICK CHAT, NET STATS,
    // WI-FI.
    static constexpr int kPlayerRows = 6;
    int player_ = 0;
    // CUSTOMIZATION: the bots made, the one chosen; a bot made or changed
    // (editingIndex_ -1: a new one), its row, what stopped its SAVE.
    std::vector<BotProfile> bots_ = readBots();
    int botRow_ = 0;
    BotProfile editing_;
    int editingIndex_ = -1;
    static constexpr int kEditName = 0, kEditIcon = 1, kEditSkill = 2, kEditSave = 3, kEditRows = 4;
    int editRow_ = 0;
    std::string editNote_;
    int chatList_ = 0; // QUICK CHAT: 0 CO-OP, 1 DEATHMATCH
    int chatRow_ = 0;
    Screen screen_ = Screen::List;
    int option_ = 0; // the OPTIONS row chosen
    // SETTINGS' rows.
    enum
    {
        kSettingScreen,
        kSettingSmooth,
        kSettingMusicOn,
        kSettingMusic,
        kSettingSong,
        kSettingSounds,
        kSettingFont,
        kSettingDebug,
        kSettingLogging,
        kSettingRows
    };
    int setting_ = 0;
    // The launcher's music: the WADs you have with songs (found once).
    std::vector<MusicWad> musicWads_;
    std::vector<std::string> fontWads_;         // (under the data directory)
    std::map<std::string, ScannedWad> scanned_; // every WAD scanned, by path
    // YOUR ICON's previews, by file and look (empty: not a picture).
    std::map<std::string, std::vector<std::uint8_t>> iconPreviews_;
    bool musicFound_ = false;
    std::vector<std::uint8_t> genmidi_; // a bank for WADs without one
    bool genmidiFound_ = false;
    // Doom's menu sounds, read once and kept (they play from these bytes).
    std::map<std::string, std::vector<std::uint8_t>> sounds_;
    int binding_ = 0; // the KEY BINDINGS row chosen
    std::vector<Tab> tabs_;
    int tab_ = 0;
    std::vector<Row> allRows_; // ALL's rows, without CURRENTLY PLAYING
    std::string playing_;      // the marked game's key (empty: none)
    int playingRow_ = -1;      // its row in ALL (-1: not shown)
    const CatalogGroup playingHeading_{"CURRENTLY PLAYING", {}};
    std::map<std::string, int> version_; // a game's chosen version, by its first version's key
    std::string fallback_;
    const Look* shown_ = nullptr;
};

} // namespace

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
