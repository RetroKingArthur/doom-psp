// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_autotest.h"
#include "core/per_game.h"
#include "game/d_session.h"
#include "game/d_cache.h"
#include "game/d_iwad.h"
#include "wad/w_wad.h"
#include "game/g_demo.h"
#include "sys/i_net.h"

#include "core/doomstat.h"
#include "game/d_main.h"
#include "game/g_game.h"
#include "ui/m_menu.h"

#include <strings.h>
#include "sys/i_system.h"
#include "core/m_argv.h"
#include "game/m_misc.h"

#include "platform/Platform.h"
#include "game/g_session.h"
#include "play/p_local.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace engine {


namespace {

using platform::PadButton;
using platform::PadState;

struct Command
{
    std::string verb;
    std::vector<std::string> args;
};

std::multimap<int, Command> g_script;
int g_frame = 0;
int g_round = 0; // ("times")
bool g_active = false;
bool g_captureDisplay = false;
PadState g_pad;
// "tap": buttons down for one poll of the pad only (a press, never a held
// button's repeat, however long frames take).
std::uint32_t g_tapped = 0;
// What the scripted on-screen keyboard returns (the "text" command).
std::string g_typed = "AUTOTEST";
bool g_keyboard = false; // ("keyboard": the launcher's own is worked)
// "waitlevel": the frame count stops until a level is being played (a
// network game's lobby takes as long as it takes).
bool g_waitLevel = false;
// "waitplayers <n>": the frame count stops until a network game's waiting
// room has n players (a controller starts the game once the others came).
int g_waitPlayers = 0;
// "countics": from then on the count goes by game tics, not main-loop
// passes (a network game waiting for another player spins the loop, more
// or less according to the machine's speed).
bool g_countTics = false;
int g_lastTic = -1;

std::uint32_t buttonMask(const std::string& name)
{
    static const std::pair<const char*, PadButton> names[] = {
        {"up", PadButton::Up},       {"down", PadButton::Down},      {"left", PadButton::Left},
        {"right", PadButton::Right}, {"cross", PadButton::South},    {"circle", PadButton::East},
        {"square", PadButton::West}, {"triangle", PadButton::North}, {"l", PadButton::LShoulder},
        {"r", PadButton::RShoulder}, {"start", PadButton::Start},    {"select", PadButton::Select},
    };
    for (const auto& [n, b] : names) {
        if (name == n)
            return static_cast<std::uint32_t>(b);
    }
    I_Error("autotest: unknown button '%s'", name.c_str());
}

// Replaces the pad with scripted state; everything else is forwarded.
class ScriptedInput final : public platform::Input
{
public:
    explicit ScriptedInput(platform::Input& real) : real_(real) {}
    void init() override { real_.init(); }
    PadState poll() override
    {
        const PadState state = g_pad;
        g_pad.buttons &= ~g_tapped;
        g_tapped = 0;
        return state;
    }
    platform::ConfirmButton confirmButton() const override
    {
        return platform::ConfirmButton::South;
    }
    bool editText(std::string_view, std::string& text, std::size_t, TextKind) override
    {
        text = g_typed;
        return true;
    }

private:
    platform::Input& real_;
};

void runCommand(const Command& c)
{
    const std::string& dir = platform::fileSystem().saveDirectory();
    if (c.verb == "hold") {
        for (const auto& b : c.args)
            g_pad.buttons |= buttonMask(b);
    } else if (c.verb == "tap") {
        for (const auto& b : c.args) {
            g_pad.buttons |= buttonMask(b);
            g_tapped |= buttonMask(b);
        }
    } else if (c.verb == "release") {
        if (c.args.empty())
            g_pad.buttons = 0;
        for (const auto& b : c.args)
            g_pad.buttons &= ~buttonMask(b);
    } else if (c.verb == "stick" && c.args.size() == 2) {
        g_pad.stickX = std::strtof(c.args[0].c_str(), nullptr);
        g_pad.stickY = std::strtof(c.args[1].c_str(), nullptr);
    } else if (c.verb == "shot" && c.args.size() == 1) {
        // A .pcx needs the game's palette and memory: not in the launcher,
        // before any game is loaded (use "display" there).
        if (W_CheckNumForName("PLAYPAL") < 0) {
            I_Printf("autotest: frame %d shot %s skipped: no game loaded yet\n", g_frame,
                     c.args[0].c_str());
            return;
        }
        const std::string path = dir + c.args[0] + ".pcx";
        M_ScreenShotTo(path.c_str());
        I_Printf("autotest: frame %d -> %s (menu %d, gamestate %d)\n", g_frame, path.c_str(),
                 M_MenuActive() ? 1 : 0, static_cast<int>(G_Session().gamestate));
    } else if (c.verb == "exit" || c.verb == "secretexit") {
        // Leaves the level as its exit switch would (tests level order,
        // intermissions and finales).
        if (G_Session().gamestate == GS_LEVEL) {
            if (c.verb == "exit")
                G_ExitLevel();
            else
                G_SecretExitLevel();
        }
    } else if (c.verb == "specials") {
        // Sets off every special line of the level but its exits, as the
        // player would by walking over, using and shooting it, in god mode
        // (tests line actions and the movers they start).
        player_t& player = players[G_Session().consoleplayer];
        if (G_Session().gamestate != GS_LEVEL || !player.mo)
            return;
        player.cheats |= CF_GODMODE;
        int count = 0;
        for (int i = 0; i < P_Level().lines.size(); ++i) {
            line_t* line = &P_Level().lines[i];
            switch (line->special) {
            case 0:
            case 11: // exits
            case 51:
            case 52:
            case 124:
            case 197:
            case 198:
            case 2069: // ID24's resetting exits
            case 2070:
            case 2071:
            case 2072:
            case 2073:
            case 2074:
                continue;
            default:
                break;
            }
            ++count;
            P_UseSpecialLine(player.mo, line, 0);
            if (line->special)
                P_CrossSpecialLine(i, 0, player.mo);
            if (line->special)
                P_ShootSpecialLine(player.mo, line);
        }
        I_Printf("autotest: frame %d: set off %d special lines\n", g_frame, count);
    } else if (c.verb == "pickup" && c.args.size() == 1) {
        // Touches a thing (its DEHACKED number) spawned at the player, as
        // walking onto it would (tests pickups).
        player_t& player = players[G_Session().consoleplayer];
        const int number = static_cast<int>(std::strtol(c.args[0].c_str(), nullptr, 10));
        if (G_Session().gamestate != GS_LEVEL || !player.mo || number < 1 || number > nummobjtypes)
            return;
        mobj_t* thing = P_SpawnMobj(player.mo->x, player.mo->y, player.mo->z,
                                    static_cast<mobjtype_t>(number - 1));
        const bool special = (thing->flags & MF_SPECIAL) != 0;
        if (special)
            P_TouchSpecialThing(thing, player.mo);
        I_Printf("autotest: frame %d: pickup %d (%s)%s\n", g_frame, number,
                 special ? "touched" : "not a pickup",
                 special && !thing->thinker.isRemoved() ? ", still there" : "");
    } else if (c.verb == "spawn" && (c.args.size() == 2 || c.args.size() == 3)) {
        // A thing (its DEHACKED number) that many units in front of the
        // player (and to its right), facing it (tests how things look).
        player_t& player = players[G_Session().consoleplayer];
        const int number = static_cast<int>(std::strtol(c.args[0].c_str(), nullptr, 10));
        const int distance = static_cast<int>(std::strtol(c.args[1].c_str(), nullptr, 10));
        if (G_Session().gamestate != GS_LEVEL || !player.mo || number < 1 || number > nummobjtypes)
            return;
        const int right =
            c.args.size() == 3 ? static_cast<int>(std::strtol(c.args[2].c_str(), nullptr, 10)) : 0;
        const angle_t a = player.mo->angle >> ANGLETOFINESHIFT;
        const angle_t r = (player.mo->angle - ANG90) >> ANGLETOFINESHIFT;
        mobj_t* thing = P_SpawnMobj(player.mo->x + distance * finecosine[a] + right * finecosine[r],
                                    player.mo->y + distance * finesine[a] + right * finesine[r],
                                    ONFLOORZ, static_cast<mobjtype_t>(number - 1));
        thing->angle = player.mo->angle + ANG180;
        I_Printf("autotest: frame %d: spawned %d\n", g_frame, number);
    } else if (c.verb == "status") {
        // The player's health, armour, ammo, weapons, keys and cheats.
        const player_t& p = players[G_Session().consoleplayer];
        std::string weapons;
        for (int w = 0; w < NUMWEAPONS; ++w)
            weapons += p.weaponowned[w] ? static_cast<char>('0' + w) : '-';
        std::string keys;
        for (int k = 0; k < NUMCARDS; ++k)
            keys += p.cards[k] ? static_cast<char>('0' + k) : '-';
        I_Printf(
            "autotest: frame %d: status health %d armor %d/%d ammo %d %d %d %d weapons %s ready %d "
            "keys %s powers %d %d %d %d %d %d cheats %d\n",
            g_frame, p.health, p.armorpoints, p.armortype, p.ammo[0], p.ammo[1], p.ammo[2],
            p.ammo[3], weapons.c_str(), static_cast<int>(p.readyweapon), keys.c_str(), p.powers[0],
            p.powers[1], p.powers[2], p.powers[3], p.powers[4], p.powers[5], p.cheats);
    } else if (c.verb == "census") {
        // Monsters alive and dead, and friendly ones (MBF) fighting monsters.
        if (G_Session().gamestate != GS_LEVEL)
            return;
        int alive = 0, dead = 0, friends = 0, fighting = 0;
        for (const mobj_t* mo : P_Mobjs()) {
            if (!(mo->flags & MF_COUNTKILL) && mo->type != MT_SKULL)
                continue;
            (mo->health > 0 ? alive : dead)++;
            if (mo->health > 0 && (mo->flags & MF_FRIEND)) {
                ++friends;
                if (mo->target && !mo->target->player)
                    ++fighting;
            }
        }
        I_Printf("autotest: frame %d: census %d alive, %d dead, %d friends (%d fighting)\n",
                 g_frame, alive, dead, friends, fighting);
    } else if (c.verb == "photo") {
        // A screenshot, as the console's button takes one (platform's).
        I_Printf("autotest: frame %d: a screenshot %s\n", g_frame,
                 platform::video().takeScreenshot() ? "asked for" : "refused");
    } else if (c.verb == "display") {
        // Capture the real display after the next frame is presented (the
        // emulator's GPU output, which a .pcx of the indexed frame lacks).
        g_captureDisplay = true;
    } else if (c.verb == "expect" && !c.args.empty()) {
        // expect menu | nomenu | level | item <NAME> | launched <TITLE> |
        // weapon <number> (the one in hand: weapontype_t) | map <episode> <map>
        // (_ stands for a space)
        bool ok = false;
        std::string what = c.args[0];
        if (what == "menu")
            ok = M_MenuActive();
        else if (what == "nomenu")
            ok = !M_MenuActive();
        else if (what == "level")
            ok = G_Session().gamestate == GS_LEVEL;
        else if (what == "item" && c.args.size() == 2) {
            // Graphic names contain '_' (M_NGAME); in text labels '_'
            // stands for a space (START_GAME), so accept either.
            const std::string exact = c.args[1];
            std::string spaced = exact;
            for (char& ch : spaced)
                if (ch == '_')
                    ch = ' ';
            what += " " + exact;
            ok = strcasecmp(M_SelectedItem(), exact.c_str()) == 0 ||
                 strcasecmp(M_SelectedItem(), spaced.c_str()) == 0;
        } else if (what == "map" && c.args.size() == 3) {
            // map <episode> <map> (DOOM II's: episode 1)
            what += " " + c.args[1] + " " + c.args[2];
            ok = G_Session().gamestate == GS_LEVEL &&
                 G_Session().gameepisode ==
                     static_cast<int>(std::strtol(c.args[1].c_str(), nullptr, 10)) &&
                 G_Session().gamemap ==
                     static_cast<int>(std::strtol(c.args[2].c_str(), nullptr, 10));
        } else if (what == "weapon" && c.args.size() == 2) {
            what += " " + c.args[1];
            ok = players[G_Session().consoleplayer].readyweapon ==
                 static_cast<int>(std::strtol(c.args[1].c_str(), nullptr, 10));
        } else if (what == "launched" && c.args.size() == 2) {
            // The launcher's choice, by its title.
            std::string title = c.args[1];
            for (char& ch : title)
                if (ch == '_')
                    ch = ' ';
            what += " " + title;
            ok = strcasecmp(D_LaunchedTitle(), title.c_str()) == 0;
        }
        if (!ok) {
            I_Printf("autotest: EXPECT FAILED at frame %d: %s (menu %d, item '%s', gamestate %d)\n",
                     g_frame, what.c_str(), M_MenuActive() ? 1 : 0, M_SelectedItem(),
                     static_cast<int>(G_Session().gamestate));
            I_Quit();
        }
        I_Printf("autotest: frame %d expect %s ok\n", g_frame, what.c_str());
    } else if (c.verb == "once" || (c.verb == "times" && c.args.size() == 1)) {
        // A script that leaves to the launcher begins again there, the same
        // one: it runs once (or so many times), then the program just ends.
        // (Counted in a file: nothing in memory outlives a game.)
        const int times =
            c.args.empty() ? 1 : static_cast<int>(std::strtol(c.args[0].c_str(), nullptr, 10));
        const std::string mark = dir + "autotest.once";
        int done = 0;
        if (std::FILE* f = std::fopen(mark.c_str(), "r")) {
            char text[16] = {};
            if (std::fgets(text, sizeof text, f))
                done = static_cast<int>(std::strtol(text, nullptr, 10));
            done = std::max(done, 1); // (an empty one: "once", as it was)
            std::fclose(f);
        }
        if (done >= times) {
            I_Printf("autotest: ran %d times already (back again): finished\n", done);
            platform::system().exit();
        }
        if (std::FILE* f = std::fopen(mark.c_str(), "w")) {
            std::fprintf(f, "%d\n", done + 1);
            std::fclose(f);
        }
        g_round = done;
    } else if (c.verb == "turns" && !c.args.empty()) {
        // This round's button held ("times": the first's the first time).
        const std::string& b = c.args[static_cast<std::size_t>(g_round) % c.args.size()];
        if (b != "-")
            g_pad.buttons |= buttonMask(b);
    } else if (c.verb == "waitlevel") {
        g_waitLevel = true;
    } else if (c.verb == "waitplayers" && c.args.size() == 1) {
        g_waitPlayers = static_cast<int>(std::strtol(c.args[0].c_str(), nullptr, 10));
    } else if (c.verb == "countics") {
        g_countTics = true;
        g_lastTic = G_Session().gametic;
    } else if (c.verb == "text" && c.args.size() == 1) {
        g_typed = c.args[0];
    } else if (c.verb == "keyboard") {
        g_keyboard = true;
    } else if (c.verb == "warp" && (c.args.size() == 1 || c.args.size() == 2)) {
        // warp <map> | warp <episode> <map>: a new game there (as -warp),
        // on the next tic.
        const int first = static_cast<int>(std::strtol(c.args[0].c_str(), nullptr, 10));
        const int episode = c.args.size() == 2 ? first : 1;
        const int map = c.args.size() == 2
                            ? static_cast<int>(std::strtol(c.args[1].c_str(), nullptr, 10))
                            : first;
        G_DeferedInitNew(sk_medium, episode, map);
        G_NextGameNotCounted(); // (a level chosen)
    } else if (c.verb == "newgame" && (c.args.size() == 1 || c.args.size() == 2)) {
        // newgame <skill 1-5> [episode]: as the menu's NEW GAME (its levels
        // count as finished: GAME DETAILS' PROGRESS).
        const int skill = static_cast<int>(std::strtol(c.args[0].c_str(), nullptr, 10));
        const int episode =
            c.args.size() == 2 ? static_cast<int>(std::strtol(c.args[1].c_str(), nullptr, 10)) : 1;
        G_DeferedInitNew(static_cast<skill_t>(std::clamp(skill, 1, 5) - 1), episode, 1);
    } else if (c.verb == "save" && c.args.size() == 1) {
        // save <slot 0-7>: as the menu's SAVE GAME (-loadgame <slot> then).
        G_SaveGame(static_cast<int>(std::strtol(c.args[0].c_str(), nullptr, 10)), "AUTOTEST");
    } else if (c.verb == "cheat" && c.args.size() == 1) {
        // cheat <code>: typed, a key a letter (as on a keyboard: IDDQD...).
        for (const char ch : c.args[0]) {
            event_t ev{};
            ev.type = ev_keydown;
            ev.data1 = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(ch)));
            D_PostEvent(&ev);
            ev.type = ev_keyup;
            D_PostEvent(&ev);
        }
    } else if (c.verb == "launcher") {
        // QUIT GAME: the game left, back to the launcher.
        I_Printf("autotest: back to the launcher at frame %d\n", g_frame);
        D_LeaveGame();
    } else if (c.verb == "quit") {
        // (What the run read from the cache and kept in it: tools/cachetest.sh.)
        const CacheStats& cache = DC_Stats();
        I_Printf("autotest: cache %d hits, %d misses, %d writes\n", cache.hits, cache.misses,
                 cache.writes);
        I_Printf("autotest: finished at frame %d\n", g_frame);
        if (G_DemoRecording())
            G_CheckDemoStatus(); // writes the demo, then quits
        I_Quit();
    } else {
        I_Error("autotest: bad command '%s'", c.verb.c_str());
    }
}

} // namespace

bool AT_TypesItself()
{
    return g_active && !g_keyboard;
}

void AT_Init()
{
    const int p = M_CheckParm("-autotest");
    if (!p || p >= myargc - 1)
        return;

    const std::string path = platform::fileSystem().programDirectory() + myargv[p + 1];
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        I_Error("autotest: cannot open %s", path.c_str());
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    file->readExact(text.data(), text.size());

    // A line a command: its frame, its verb, its arguments, split at white
    // space, a # to the line's end a comment. (By hand: no string streams in
    // the program, their library's locales half a megabyte of it.)
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(at, end - at);
        line = line.substr(0, line.find('#'));
        at = end + 1;
        std::vector<std::string> words;
        for (std::size_t i = 0; i < line.size();) {
            while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i])))
                ++i;
            const std::size_t first = i;
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])))
                ++i;
            if (i > first)
                words.push_back(line.substr(first, i - first));
        }
        if (words.empty())
            continue;
        // The frame: the first word's number, what follows it in the word
        // the verb's start (as a stream read them).
        char* rest = nullptr;
        const long frame = std::strtol(words[0].c_str(), &rest, 10);
        if (rest == words[0].c_str())
            continue;
        if (*rest)
            words[0] = rest;
        else
            words.erase(words.begin());
        if (words.empty())
            continue;
        Command c;
        c.verb = words[0];
        c.args.assign(words.begin() + 1, words.end());
        g_script.emplace(static_cast<int>(frame), c);
    }

    static ScriptedInput scripted(platform::input());
    platform::Services services = platform::services();
    services.input = &scripted;
    platform::install(services);

    g_active = true;
    I_Printf("autotest: %d commands from %s\n", static_cast<int>(g_script.size()), path.c_str());
}

void AT_Frame()
{
    if (!g_active)
        return;
    // The previous frame has been presented by now.
    if (g_captureDisplay) {
        g_captureDisplay = false;
        platform::video().captureDisplay();
    }
    if (g_waitPlayers > 0) {
        if (I_NetWaitingPlayers() < g_waitPlayers)
            return;
        I_Printf("autotest: frame %d: %d players in the waiting room\n", g_frame, g_waitPlayers);
        g_waitPlayers = 0;
    }
    if (g_waitLevel) {
        if (G_Session().gamestate != GS_LEVEL || G_Session().gametic == 0)
            return;
        g_waitLevel = false;
        I_Printf("autotest: frame %d: in the level\n", g_frame);
    }
    if (g_countTics) {
        if (G_Session().gametic == g_lastTic)
            return;
        g_lastTic = G_Session().gametic;
    }
    const auto range = g_script.equal_range(g_frame);
    for (auto it = range.first; it != range.second; ++it)
        runCommand(it->second);
    ++g_frame;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_round, g_countTics, g_waitLevel, g_waitPlayers, g_captureDisplay, g_pad, g_frame,
         g_active, g_script, g_tapped, g_lastTic, g_keyboard);
PER_GAME_REMADE([] { g_typed = "AUTOTEST"; });

} // namespace engine
