// SPDX-License-Identifier: GPL-2.0-or-later
//
// Network games over Chocolate Doom's protocol (net/): the network brought
// up, a server run when hosting (this player reaching it through a
// loopback), the waiting room on screen, and while playing the tic
// commands to and from the server (d_net.cpp runs them). Chocolate Doom
// and Crispy Doom players can join our games, and we theirs. The
// launcher's ONLINE and HOST A GAME screens pass the arguments (see
// i_net.h); its game browser asks for games with the protocol's queries.
//
#include "sys/i_net.h"
#include "core/per_game.h"

#include "game/d_files.h"
#include "bot/b_bot.h"
#include "core/d_items.h"
#include "core/deh_misc.h"
#include "core/deh_tables.h"
#include "core/doomstat.h"
#include "core/info.h"
#include "core/m_argv.h"
#include "core/m_swap.h"
#include "core/z_zone.h"
#include "game/d_autotest.h"
#include "game/d_main.h"
#include "game/d_session.h"
#include "game/d_options.h"
#include "game/d_player.h"
#include "game/g_session.h"
#include "game/m_settings.h"
#include "game/d_icon.h"
#include "game/g_game.h"
#include "game/m_misc.h"
#include "net/net_client.h"
#include "net/net_extras.h"
#include "net/net_server.h"
#include "net/net_transport.h"
#include "platform/Platform.h"
#include "render/v_buttons.h"
#include "render/v_video.h"
#include "sys/i_system.h"
#include "sys/i_video.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace engine {

namespace {

// The port games are hosted on unless -port says otherwise: Chocolate
// Doom's, where its players and their searches look.
constexpr std::uint16_t kDefaultPort = kNetDefaultPort;
// Silence before the host drops a player (Chocolate Doom's 30 s).
constexpr std::uint32_t kDropAfterMs = NetConnection::kTimeoutMs;

// A socket: local wireless or UDP alike, its datagrams counted.
class SocketTransport final : public NetTransport
{
public:
    explicit SocketTransport(std::unique_ptr<platform::DatagramSocket> socket)
        : socket_(std::move(socket))
    {}
    void send(const platform::NetAddress& to, const void* data, std::size_t size) override
    {
        ++sent;
        socket_->send(to, data, size);
    }
    int receive(void* data, std::size_t capacity, platform::NetAddress& from) override
    {
        const int size = socket_->receive(data, capacity, from);
        if (size >= 0)
            ++received;
        return size;
    }

    unsigned sent = 0;
    unsigned received = 0;

private:
    std::unique_ptr<platform::DatagramSocket> socket_;
};

std::unique_ptr<SocketTransport> g_socket;
std::unique_ptr<NetLoopback> g_loopback;
NetServer g_server;
bool g_hosting = false;
NetClient g_client;
// The host's bots: each a player of its own on the server, through memory.
struct NetBot
{
    std::string name;
    std::string icon; // (its PNG's path; empty: none)
    NetLoopback loop;
    NetClient client;
    NetExtrasClient extras; // (who it is, its icon: as a player's)
    bool joined = false;    // connect() called
    bool started = false;   // startGame() called
};
std::vector<std::unique_ptr<NetBot>> g_netBots;
// PSP DOOM's extensions (players' IDs and icons, pings): between our
// players only.
NetExtrasClient g_extras;
NetExtrasServer g_extrasServer;
// A game continuing a saved game: the host's save (I_NetSavedGame).
std::vector<std::uint8_t> g_savedGame;
bool g_playing = false; // the game started
// The players' names, as the waiting room last showed them (by number).
std::string g_names[MAXPLAYERS];

std::uint32_t nowMs()
{
    return static_cast<std::uint32_t>(platform::system().microseconds() / 1000);
}

std::string describe(const platform::NetAddress& a)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u:%u", a.bytes[0], a.bytes[1], a.bytes[2],
                  a.bytes[3], a.port);
    return text;
}

std::string upper(std::string text)
{
    for (char& c : text)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// --- What every player must have loaded alike ------------------------------------

// The WAD directory's checksum exactly as Chocolate Doom computes it
// (W_Checksum): each lump's name, its file's number (in the order files
// first appear), position and size.
Sha1Digest wadChecksum()
{
    Sha1 sha1;
    std::map<int, int> fileNumbers;
    for (int i = 0; i < W_NumLumps(); ++i) {
        const lumpinfo_t& lump = lumpinfo[i];
        char name[9] = {};
        std::memcpy(name, lump.name, 8);
        const auto found = fileNumbers.find(lump.source);
        const int file = found != fileNumbers.end()
                             ? found->second
                             : (fileNumbers[lump.source] = static_cast<int>(fileNumbers.size()));
        sha1.updateString(name);
        sha1.updateInt32(static_cast<std::uint32_t>(file));
        sha1.updateInt32(static_cast<std::uint32_t>(lump.position));
        sha1.updateInt32(static_cast<std::uint32_t>(lump.size));
    }
    return sha1.finish();
}

// The patches applied, as Chocolate Doom's DEH_Checksum sees them: the
// tables a DEHACKED patch can change, hashed section by section in its
// order (ammo, frames, misc values, code pointers, things, weapons), each
// value as 32 bits, over the original games' entries (967 frames, 137
// things). What only our ports' patches reach (MBF21's fields, added
// entries) is outside it, as Chocolate Doom cannot load those.
Sha1Digest dehChecksum()
{
    Sha1 sha1;
    auto add = [&sha1](long value) { sha1.updateInt32(static_cast<std::uint32_t>(value)); };
    const int* clip = DEH_EditClipAmmo();
    const int* max = DEH_EditMaxAmmo();
    for (int i = 0; i < NUMAMMO; ++i) {
        add(clip[i]);
        add(max[i]);
    }
    for (int i = 0; i < NUMSTATES; ++i) {
        const state_t& state = states[i];
        add(state.sprite);
        add(state.frame);
        add(state.tics);
        add(state.nextstate);
        add(state.misc1);
        add(state.misc2);
    }
    const DehMisc& misc = DEH_Misc();
    for (const int value :
         {misc.initialHealth, misc.initialBullets, misc.maxHealth, misc.maxArmor,
          misc.greenArmorClass, misc.blueArmorClass, misc.maxSoulsphere, misc.soulsphereHealth,
          misc.megasphereHealth, misc.godModeHealth, misc.idfaArmor, misc.idfaArmorClass,
          misc.idkfaArmor, misc.idkfaArmorClass, misc.bfgCellsPerShot})
        add(value);
    // Each frame's action as the first original frame that had it (-1:
    // none had).
    for (int i = 0; i < NUMSTATES; ++i) {
        const actionf_t action = states[i].action;
        int first = -1;
        for (int j = 0; j < NUMSTATES && first < 0; ++j) {
            const actionf_t original = INFO_OriginalAction(j);
            if (original.mobj == action.mobj && original.psp == action.psp)
                first = j;
        }
        add(first);
    }
    for (int i = 0; i < MT_PUSH; ++i) { // (the original games' things)
        const mobjinfo_t& thing = mobjinfo[i];
        for (const int value :
             {thing.doomednum,   thing.spawnstate,   thing.spawnhealth, thing.seestate,
              thing.seesound,    thing.reactiontime, thing.attacksound, thing.painstate,
              thing.painchance,  thing.painsound,    thing.meleestate,  thing.missilestate,
              thing.deathstate,  thing.xdeathstate,  thing.deathsound,  thing.speed,
              thing.radius,      thing.height,       thing.mass,        thing.damage,
              thing.activesound, thing.flags,        thing.raisestate})
            add(value);
    }
    for (int i = 0; i < NUMWEAPONS; ++i) {
        const weaponinfo_t& weapon = weaponinfo[i];
        for (const int value : {static_cast<int>(weapon.ammo), weapon.upstate, weapon.downstate,
                                weapon.readystate, weapon.atkstate, weapon.flashstate})
            add(value);
    }
    return sha1.finish();
}

NetConnectData connectData(int maxPlayers)
{
    NetConnectData data;
    data.gamemode = D_Game().gamemode;
    data.gamemission = D_Game().gamemission;
    data.maxPlayers = maxPlayers;
    data.isFreedoom = W_CheckNumForName("FREEDOOM") >= 0 ? 1 : 0;
    data.wadSha1 = wadChecksum();
    data.dehSha1 = dehChecksum();
    // Recording a demo (its turning in whole 256ths): everyone turns as
    // coarsely, as Chocolate Doom asks, or this player's own turns would
    // be played rounded here and whole everywhere else (out of sync).
    data.lowresTurn = M_CheckParm("-record") ? 1 : 0;
    return data;
}

// --- Our extension to query answers: which game, how it is set up ---------------

// After Chocolate Doom's fields (its readers stop before): "PSPD", a
// version, the game's fingerprint, mode, skill, episode (0: MAPxx), map,
// the host's name and the title; from version 2, whether it continues a
// saved game and the save's name (version 1's readers stop before).
constexpr char kExtraMagic[] = "PSPD";

std::vector<std::uint8_t> encodeExtra(const NetGameInfo& info)
{
    NetPacket packet;
    packet.writeBytes(reinterpret_cast<const std::uint8_t*>(kExtraMagic), 4);
    packet.writeU8(2);
    packet.writeU32(info.fingerprint);
    packet.writeU8(static_cast<unsigned>(info.mode));
    packet.writeU8(static_cast<unsigned>(info.skill));
    packet.writeU8(static_cast<unsigned>(info.episode));
    packet.writeU8(static_cast<unsigned>(info.map));
    packet.writeString(info.host.substr(0, 16));
    packet.writeString(info.title.substr(0, 60));
    packet.writeU8(info.saved ? 1 : 0);
    packet.writeString(info.savedName.substr(0, 24));
    return packet.bytes();
}

bool decodeExtra(NetPacket& packet, NetGameInfo& info)
{
    std::uint8_t magic[4];
    unsigned version = 0;
    unsigned fingerprint = 0;
    unsigned mode = 0;
    unsigned skill = 0;
    unsigned episode = 0;
    unsigned map = 0;
    if (!packet.readBytes(magic, 4) || std::memcmp(magic, kExtraMagic, 4) != 0 ||
        !packet.readU8(version) || version < 1 || !packet.readU32(fingerprint) ||
        !packet.readU8(mode) || !packet.readU8(skill) || !packet.readU8(episode) ||
        !packet.readU8(map) || !packet.readSafeString(info.host) ||
        !packet.readSafeString(info.title))
        return false;
    info.fingerprint = fingerprint;
    info.mode = static_cast<int>(mode);
    info.skill = static_cast<int>(skill);
    info.episode = static_cast<int>(episode);
    info.map = static_cast<int>(map);
    unsigned saved = 0;
    info.saved =
        version >= 2 && packet.readU8(saved) && saved != 0 && packet.readSafeString(info.savedName);
    if (!info.saved)
        info.savedName.clear();
    return true;
}

// --- The screen while the network comes up and players meet ----------------------

// The small font's width of a character (see drawText).
int charWidth(char ch)
{
    if (V_IsButtonChar(ch))
        return V_ButtonAdvance(ch);
    const int c = std::toupper(static_cast<unsigned char>(ch));
    char name[9];
    std::snprintf(name, sizeof(name), "STCFN%.3d", c);
    const int lump = c > ' ' ? W_CheckNumForName(name) : -1;
    return lump < 0 ? 4 : SHORT(W_CacheLumpNumAs<patch_t>(lump, PU_CACHE)->width);
}

int textWidth(const char* text)
{
    int width = 0;
    for (; *text; ++text)
        width += charWidth(*text);
    return width;
}

// Text drawn straight from the WAD's small font (the HUD is not set up yet
// when the network starts); what would pass the screen's edge is not.
void drawText(int x, int y, const char* text)
{
    const int right = SCREENWIDTH - 2 * WIDESCREENDELTA;
    for (; *text; ++text) {
        if (x + charWidth(*text) > right)
            break;
        if (V_IsButtonChar(*text)) {
            V_DrawClassicButton(x, y, *text, W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE));
            x += V_ButtonAdvance(*text);
            continue;
        }
        const int c = std::toupper(static_cast<unsigned char>(*text));
        char name[9];
        std::snprintf(name, sizeof(name), "STCFN%.3d", c);
        const int lump = c > ' ' ? W_CheckNumForName(name) : -1;
        if (lump < 0) {
            x += 4;
            continue;
        }
        const patch_t* patch = W_CacheLumpNumAs<patch_t>(lump, PU_CACHE);
        V_DrawPatch(x, y, 0, const_cast<patch_t*>(patch));
        x += SHORT(patch->width);
    }
}

// `text` cut to `room` wide.
std::string fitted(std::string text, int room)
{
    while (!text.empty() && textWidth(text.c_str()) > room)
        text.pop_back();
    return text;
}

// The bottom, as on every screen (render/v_buttons): a note, and the
// buttons.
void drawBottom(const std::string& note, const std::vector<V_Hint>& hints)
{
    const int width = SCREENWIDTH - 2 * WIDESCREENDELTA;
    if (!note.empty())
        drawText(kHintEdge, V_HintNoteY(), fitted(note, width - 2 * kHintEdge).c_str());
    for (const V_PlacedHint& p :
         V_PlaceHints(hints, "", width, [](const std::string& t) { return textWidth(t.c_str()); }))
        drawText(p.x, V_HintLineY(), fitted(p.text, p.room).c_str());
}

// The lines, and the bottom.
void drawLines(const std::vector<std::string>& lines, const std::string& note = {},
               const std::vector<V_Hint>& hints = {})
{
    std::memset(screens[0], 0, SCREENPITCH * SCREENHEIGHT);
    // (A long line starts further left, to fit.)
    const int width = SCREENWIDTH - 2 * WIDESCREENDELTA;
    const int right = width - 8;
    int y = 64;
    for (const std::string& line : lines) {
        drawText(std::max(8, std::min(40, right - textWidth(line.c_str()))), y, line.c_str());
        y += 14;
    }
    drawBottom(note, hints);
    I_FinishUpdate();
}

// --- The waiting room ------------------------------------------------------------------

// Its cards: two a row, Doom's four places (MAXPLAYERS) in two rows.
constexpr int kCardWidth = 150, kCardHeight = 41, kCardGap = 8, kCardRowGap = 6;
constexpr int kCardsTop = 52, kCardRows = (MAXPLAYERS + 1) / 2;

// A player's colour (green, indigo, brown, red, as the game's), as a
// palette index for a card's frame.
int playerColour(int player)
{
    static const int kColours[] = {0x70 + 3, 0x60 + 3, 0x40 + 3, 0x20 + 3};
    return kColours[player % 4];
}

// A rectangle's outline, in the 320-wide screen's coordinates.
void drawFrame(int x, int y, int width, int height, int colour)
{
    const auto c = static_cast<std::uint8_t>(colour);
    auto at = [](int px, int py) -> std::uint8_t& {
        return screens[0][V_ClassicY(py) * SCREENPITCH + V_ClassicX(px)];
    };
    for (int i = x; i < x + width; ++i) {
        at(i, y) = c;
        at(i, y + height - 1) = c;
    }
    for (int j = y; j < y + height; ++j) {
        at(x, j) = c;
        at(x + width - 1, j) = c;
    }
}

const patch_t* playerIcon(int player);

// A player's picture at (x, y), kIconWidth x kIconHeight: their icon once
// it has come, else the marine's face (STFST01) on their colour (STPB0-3),
// as the status bar shows them.
void drawPlayerPicture(int player, int x, int y)
{
    if (const patch_t* icon = playerIcon(player)) {
        V_DrawPatch(x, y, 0, const_cast<patch_t*>(icon));
        return;
    }
    char name[9];
    std::snprintf(name, sizeof(name), "STPB%d", player % 4);
    if (W_CheckNumForName(name) >= 0) {
        const auto* back = W_CacheLumpNameAs<patch_t>(name, PU_CACHE);
        V_DrawPatch(x + (kIconWidth - SHORT(back->width)) / 2 + SHORT(back->leftoffset),
                    y + (kIconHeight - SHORT(back->height)) / 2 + SHORT(back->topoffset), 0,
                    const_cast<patch_t*>(back));
    }
    if (W_CheckNumForName("STFST01") >= 0) {
        const auto* face = W_CacheLumpNameAs<patch_t>("STFST01", PU_CACHE);
        V_DrawPatch(x + (kIconWidth - SHORT(face->width)) / 2 + SHORT(face->leftoffset),
                    y + (kIconHeight - SHORT(face->height)) / 2 + SHORT(face->topoffset), 0,
                    const_cast<patch_t*>(face));
    }
}

// A player's icon as a picture, once it has come; null else.
const patch_t* playerIcon(int player)
{
    static std::map<int, std::vector<std::uint8_t>> made; // (by player and icon hash)
    PER_GAME(made);
    if (const std::vector<std::uint8_t>* packed = g_extras.iconOf(player)) {
        const int key =
            player * 1000003 + static_cast<int>(NetPlayerInfo::hashOf(*packed) % 1000003);
        auto& patch = made[key];
        PlayerIcon icon;
        if (patch.empty() && D_UnpackIcon(packed->data(), packed->size(), icon))
            patch = D_IconPatch(icon);
        if (!patch.empty())
            return reinterpret_cast<const patch_t*>(patch.data());
    }
    return nullptr;
}

// The waiting room: the title and what to know (the game, the address),
// a card for each of Doom's four places (the player's picture, name, number, HOST / YOU,
// ping; WAITING... where no one is yet), then `status` and the bottom.
void drawWaitingRoom(const std::vector<std::string>& top, const NetWaitData& wait, int places,
                     const std::vector<std::string>& status, const std::string& note,
                     const std::vector<V_Hint>& hints)
{
    std::memset(screens[0], 0, SCREENPITCH * SCREENHEIGHT);
    const int width = SCREENWIDTH - 2 * WIDESCREENDELTA;
    int y = 6;
    for (const std::string& line : top) {
        const std::string shown = fitted(line, width - 16);
        drawText((width - textWidth(shown.c_str())) / 2, y, shown.c_str());
        y += 11;
    }
    const int left = (width - 2 * kCardWidth - kCardGap) / 2;
    for (int slot = 0; slot < places; ++slot) {
        const int x = left + (slot % 2) * (kCardWidth + kCardGap);
        const int cy = kCardsTop + (slot / 2) * (kCardHeight + kCardRowGap);
        const bool here = slot < wait.numPlayers;
        drawFrame(x, cy, kCardWidth, kCardHeight, here ? playerColour(slot) : 0x60 + 10);
        if (!here) {
            drawText(x + 42, cy + 16, "WAITING...");
            continue;
        }
        drawPlayerPicture(slot, x + 3, cy + 4);
        const std::string name = D_CleanName(wait.playerNames[static_cast<std::size_t>(slot)]);
        drawText(x + 42, cy + 5, fitted(name.empty() ? "PLAYER" : name, kCardWidth - 46).c_str());
        std::string tags = std::to_string(slot + 1);
        if (slot == 0)
            tags += "  HOST";
        if (slot == wait.consolePlayer)
            tags += "  YOU";
        drawText(x + 42, cy + 17, tags.c_str());
        // (the host knows everyone's ping; a player its own, to the host)
        std::uint32_t ping = 0;
        if (g_hosting && slot != wait.consolePlayer)
            ping = g_extrasServer.pingOf(slot);
        else if (!g_hosting && slot == wait.consolePlayer)
            ping = g_extras.ping();
        if (ping)
            drawText(x + 42, cy + 29, (std::to_string(ping) + " MS").c_str());
    }
    y = kCardsTop + kCardRows * (kCardHeight + kCardRowGap) + 2;
    for (const std::string& line : status) {
        const std::string shown = fitted(line, width - 16);
        drawText((width - textWidth(shown.c_str())) / 2, y, shown.c_str());
        y += 10;
    }
    drawBottom(note, hints);
    I_FinishUpdate();
}

// The buttons pressed since the last call (held ones count once).
std::uint32_t pressedButtons()
{
    static std::uint32_t previous = ~0u; // nothing counts until released once
    PER_GAME(previous);
    const std::uint32_t buttons = platform::input().poll().buttons;
    const std::uint32_t pressed = buttons & ~previous;
    previous = buttons;
    return pressed;
}

// The back button (Circle; Cross where Circle confirms) and its glyph.
platform::PadButton backButton()
{
    return V_BackButton() == PadGlyph::Cross ? platform::PadButton::South
                                             : platform::PadButton::East;
}

// The back button's CANCEL, at the bottom.
std::vector<V_Hint> cancelHints()
{
    return {{V_BackButton(), "CANCEL"}};
}

// HOME (the system's quit) while the network comes up or waits: out at
// once, the network down, the log written (the system ends a program that
// takes too long, log or not).
void quitIfAsked()
{
    if (platform::system().quitRequested()) {
        I_Printf("I_StartNetGame: quit\n");
        I_ShutdownNetwork();
        platform::system().exit();
    }
}

// The back button or Start: back to the launcher.
bool cancelIn(std::uint32_t pressed)
{
    return (pressed & (static_cast<std::uint32_t>(platform::PadButton::Start) |
                       static_cast<std::uint32_t>(backButton()))) != 0;
}

bool cancelPressed()
{
    quitIfAsked();
    return cancelIn(pressedButtons());
}

// Leaves the server (and takes ours down), waiting a little for the
// others to be told.
void leave()
{
    if (g_hosting)
        g_server.shutdown();
    g_client.disconnect();
    for (const std::unique_ptr<NetBot>& bot : g_netBots)
        bot->client.disconnect();
    const std::uint32_t began = nowMs();
    while (nowMs() - began < 2000) {
        const std::uint32_t now = nowMs();
        if (g_hosting)
            g_server.run(now);
        g_client.run(now);
        for (const std::unique_ptr<NetBot>& bot : g_netBots)
            bot->client.run(now);
        const bool clientDone = g_client.state() == NetClient::State::Disconnected ||
                                g_client.state() == NetClient::State::Idle;
        if (clientDone && (!g_hosting || !g_server.anyConnected()))
            break;
        platform::system().sleepMicroseconds(5000);
    }
    g_hosting = false;
    g_playing = false;
    g_netBots.clear();
}

[[noreturn]] void giveUp(const std::string& why)
{
    I_Printf("I_StartNetGame: %s\n", why.c_str());
    // The game is left; one started directly (-iwad, the host build) has
    // nowhere to go back to: an error.
    if (!M_CheckParm("-iwad"))
        D_LeaveGame();
    I_Error("Network game: %s", why.c_str());
}

// The game ends here for this player: why, then back to the launcher.
[[noreturn]] void endNetGame(const std::string& why)
{
    drawLines({why});
    platform::system().sleepMicroseconds(3000000);
    giveUp(why);
}

std::uint16_t portArgument()
{
    const int p = M_CheckParm("-port");
    if (p && p < myargc - 1)
        return static_cast<std::uint16_t>(std::strtol(myargv[p + 1], nullptr, 10));
    return kDefaultPort;
}

// -wifi <n>: the system's saved connection n, without its dialog (0: the
// dialog).
int wifiArgument()
{
    const int w = M_CheckParm("-wifi");
    return w && w < myargc - 1 ? static_cast<int>(std::strtol(myargv[w + 1], nullptr, 10)) : 0;
}

// The saved connection being tried without the dialog (for the screen).
std::string g_wifiTrying;
// The remembered connection begun in the background (I_WifiPrepare), and
// whether it failed (then the dialog asks at once).
std::string g_wifiPreparing;
bool g_wifiPrepareFailed = false;

// Wi-Fi up: -wifi <n> that connection; else (OPTIONS: MULTIPLAYER: WI-FI
// AUTO) the one last used, found by its name among the saved ones (the
// PSP's Network Settings: renumbering them does not lose it), without the
// system's dialog, the dialog if it does not connect (not if cancelled);
// else (ASK) the dialog. The connection used is remembered.
bool connectWifi(platform::Network& network, const std::function<bool()>& progress)
{
    if (const int given = wifiArgument(); given > 0)
        return network.connectInternet(progress, given);
    bool cancelled = false;
    const auto watched = [&progress, &cancelled]() {
        cancelled = cancelled || !progress();
        return !cancelled;
    };
    const std::string remembered = M_Settings().wifi_name;
    const bool prepareFailed = g_wifiPrepareFailed;
    g_wifiPrepareFailed = false;
    g_wifiPreparing.clear();
    if (prepareFailed)
        I_Printf("I_Net: Wi-Fi: the saved network did not connect: the system's dialog\n");
    if (!M_Settings().wifi_ask && !remembered.empty() && !prepareFailed) {
        if (const int number = network.connectionNumber(remembered); number > 0) {
            I_Printf("I_Net: Wi-Fi: the saved network (connection %d), no dialog\n", number);
            g_wifiTrying = remembered;
            const bool up = network.connectInternet(watched, number);
            g_wifiTrying.clear();
            if (up)
                return true;
            if (cancelled)
                return false;
            I_Printf("I_Net: Wi-Fi: the saved network did not connect: the system's dialog\n");
        } else {
            I_Printf("I_Net: Wi-Fi: the saved network is no longer saved: the system's dialog\n");
        }
    }
    if (!network.connectInternet(watched, 0))
        return false;
    const std::string used = network.connectionName();
    if (!used.empty() && used != remembered) {
        M_EditSettings().wifi_name = strdup(used.c_str()); // (kept, as the config's strings are)
        M_SaveDefaults();
        I_Printf("I_Net: Wi-Fi: the network chosen remembered\n");
    }
    return true;
}

// The silence before the host drops a player, or a player gives up on the
// host: -nettimeout seconds (0: never; an emulator running faster than
// real time would give up on others that are only loading).
std::uint32_t dropAfterMs()
{
    const int p = M_CheckParm("-nettimeout");
    if (!p || p >= myargc - 1)
        return kDropAfterMs;
    const long seconds = std::strtol(myargv[p + 1], nullptr, 10);
    return seconds <= 0 ? UINT32_MAX / 2 : static_cast<std::uint32_t>(seconds * 1000);
}

// "host[:port]" (the default port if none) to an address.
bool parseAddress(platform::Network& network, const std::string& text,
                  platform::NetAddress& address)
{
    std::string host = text;
    address.port = kDefaultPort;
    const std::size_t colon = host.rfind(':');
    if (colon != std::string::npos) {
        address.port =
            static_cast<std::uint16_t>(std::strtol(host.c_str() + colon + 1, nullptr, 10));
        host.resize(colon);
    }
    return network.resolve(host, address);
}

// The master server that lists the internet's public games: -masterserver
// (doomargs.txt has one, as the game writes it); "" if none (the internet's
// games neither listed nor found).
std::string masterServerName()
{
    const int m = M_CheckParm("-masterserver");
    return m && m < myargc - 1 ? myargv[m + 1] : std::string();
}

// An address on a home network (or this machine): no router between.
bool privateAddress(const platform::NetAddress& a)
{
    return a.bytes[0] == 10 || a.bytes[0] == 127 || (a.bytes[0] == 192 && a.bytes[1] == 168) ||
           (a.bytes[0] == 172 && a.bytes[1] >= 16 && a.bytes[1] < 32) ||
           (a.bytes[0] == 169 && a.bytes[1] == 254);
}

// Hosting with -public (HOST A GAME: LIST ON THE INTERNET): the master
// server's address ("" if it could not be found), and what the waiting
// room says of the listing.
bool g_listing = false;
bool g_noMaster = false;
std::string listingNote()
{
    if (!g_listing)
        return {};
    if (g_noMaster)
        return masterServerName().empty() ? "NOT LISTED: NO MASTER SERVER SET"
                                          : "NOT LISTED: NO MASTER SERVER FOUND";
    switch (g_server.masterState()) {
    case NetServer::MasterState::Listed:
        return "LISTED ON THE INTERNET";
    case NetServer::MasterState::Refused:
    case NetServer::MasterState::NoAnswer:
        return "NOT LISTED: FORWARD UDP PORT " + std::to_string(portArgument());
    default:
        return "LISTING ON THE INTERNET...";
    }
}

// An icon (a PNG under the data directory: OPTIONS: MULTIPLAYER: YOUR
// ICON, or a bot's) in the game's palette, packed for the others; none if
// not chosen, or the file is gone or no picture.
std::vector<std::uint8_t> packedIcon(const std::string& chosen)
{
    if (chosen.empty())
        return {};
    auto file = platform::fileSystem().open(platform::fileSystem().saveDirectory() + chosen,
                                            platform::File::Mode::Read);
    if (!file || file->size() > (4 << 20)) {
        I_Printf("I_StartNetGame: icon %s: not there\n", chosen.c_str());
        return {};
    }
    // Made once for this picture (its name and size) in this game's
    // palette: kept in players/.
    const auto* playpal = W_CacheLumpNameAs<std::uint8_t>("PLAYPAL", PU_CACHE);
    std::uint32_t key = 2166136261u;
    auto add = [&key](std::uint8_t b) { key = (key ^ b) * 16777619u; };
    for (char c : chosen + ":" + std::to_string(file->size()))
        add(static_cast<std::uint8_t>(c));
    for (int i = 0; i < 768; ++i)
        add(playpal[i]);
    char name[32];
    std::snprintf(name, sizeof(name), "own-%08x.icon", static_cast<unsigned>(key));
    const std::string kept = GameFiles::playersFolder() + name;
    if (auto cached = platform::fileSystem().open(kept, platform::File::Mode::Read);
        cached && cached->size() > 0 &&
        cached->size() <= static_cast<std::int64_t>(NetPlayerInfo::kMaxIcon)) {
        std::vector<std::uint8_t> packed(static_cast<std::size_t>(cached->size()));
        if (cached->readExact(packed.data(), packed.size())) {
            I_Printf("I_StartNetGame: icon %s (kept)\n", chosen.c_str());
            return packed;
        }
    }
    std::vector<std::uint8_t> png(static_cast<std::size_t>(file->size()));
    PlayerIcon icon;
    if (!file->readExact(png.data(), png.size()) ||
        !D_IconFromPng(png.data(), png.size(), playpal, icon)) {
        I_Printf("I_StartNetGame: icon %s: not a picture this reads\n", chosen.c_str());
        return {};
    }
    I_Printf("I_StartNetGame: icon %s\n", chosen.c_str());
    std::vector<std::uint8_t> packed = D_PackIcon(icon);
    M_WriteFile(kept.c_str(), packed.data(), static_cast<int>(packed.size()));
    return packed;
}

std::vector<std::uint8_t> ownIcon()
{
    return packedIcon(M_Settings().player_icon);
}

// A bot's ID: this console's, made its own by the bot's name (the same
// each game, so the others keep its icon).
NetPlayerInfo::Id botId(const std::string& name)
{
    const NetPlayerInfo::Id console = D_PlayerId();
    std::uint64_t hash = 14695981039346656037ull;
    auto add = [&hash](std::uint8_t b) { hash = (hash ^ b) * 1099511628211ull; };
    for (const std::uint8_t b : console)
        add(b);
    for (const char c : "bot " + name)
        add(static_cast<std::uint8_t>(c));
    NetPlayerInfo::Id id{};
    for (std::size_t i = 0; i < id.size(); ++i)
        id[i] = static_cast<std::uint8_t>(hash >> (8 * i));
    return id;
}

// Runs the server (hosting) and this player's client, and our extensions.
void runNetwork(std::uint32_t now)
{
    if (g_hosting) {
        g_server.run(now);
        g_extrasServer.run(now);
    }
    g_client.run(now);
    g_extras.run(now);
    // (Each player's icon logged as it comes, once.)
    static std::uint32_t logged = 0;
    PER_GAME(logged);
    for (int p = 0; p < MAXPLAYERS; ++p)
        if (!(logged & (1u << p)) && g_extras.iconOf(p)) {
            logged |= 1u << p;
            const NetPlayerInfo* info = g_extras.infoOf(p);
            I_Printf("I_NetRun: player %d's icon has come (%s)\n", p + 1,
                     info ? info->name.c_str() : "?");
        }
    for (const std::unique_ptr<NetBot>& bot : g_netBots) {
        bot->client.run(now);
        bot->extras.run(now);
        // (What the server sends a bot is everyone's commands: the host's
        // own player has them; a bot's are let go.)
        std::array<NetTiccmd, kNetMaxPlayers> cmds;
        std::array<bool, kNetMaxPlayers> ingame;
        while (bot->client.takeTic(cmds, ingame)) {
        }
    }
}

// Hosting: the bots join once the host is in (theirs the places after),
// and get ready with it.
void runBots(const NetGameSettings& wanted, int maxPlayers, std::uint32_t now)
{
    if (!g_hosting || !g_client.hasWaitData())
        return;
    for (const std::unique_ptr<NetBot>& bot : g_netBots) {
        if (!bot->joined) {
            bot->client.setTimeout(dropAfterMs());
            bot->extras.attach(&bot->client);
            bot->extras.setIconStore(&D_IconStore());
            bot->extras.setPlayer(botId(bot->name), bot->name, packedIcon(bot->icon));
            bot->client.connect(&bot->loop.client(), NetLoopback::address(),
                                connectData(maxPlayers), bot->name, now);
            bot->joined = true;
            I_Printf("I_StartNetGame: bot %s joins\n", bot->name.c_str());
            return; // (one at a time: in order)
        }
        if (bot->client.state() == NetClient::State::Connecting)
            return;
        if (bot->client.state() == NetClient::State::WaitingStart && !bot->started) {
            bot->client.startGame(wanted);
            bot->started = true;
        }
    }
}

void logServer()
{
    for (const std::string& line : g_server.takeLog())
        I_Printf("I_NetRun: %s\n", line.c_str());
}

// -join: the first server nearby waiting for players of this game, asked
// on `broadcast` (Chocolate Doom's queries); false if cancelled.
bool findServer(const platform::NetAddress& broadcast, const char* title,
                platform::NetAddress& found)
{
    I_Printf("I_StartNetGame: looking for a game nearby\n");
    std::uint32_t lastAsked = 0;
    bool asked = false;
    bool sawOther = false;
    while (true) {
        quitIfAsked();
        const std::uint32_t now = nowMs();
        if (!asked || now - lastAsked >= 500) {
            NetPacket query;
            query.writeU16(kNetQuery);
            g_socket->send(broadcast, query.data(), query.size());
            lastAsked = now;
            asked = true;
        }
        std::uint8_t buffer[2048];
        platform::NetAddress from;
        int size;
        while ((size = g_socket->receive(buffer, sizeof(buffer), from)) >= 0) {
            NetPacket packet(buffer, static_cast<std::size_t>(size));
            unsigned type = 0;
            NetQueryData query;
            if (!packet.readU16(type) || type != kNetQueryResponse ||
                !NetReadQueryData(packet, query))
                continue;
            if (query.serverState != 0)
                continue; // playing already
            NetGameInfo info;
            const bool ours = decodeExtra(packet, info);
            if (query.gamemode != D_Game().gamemode || query.gamemission != D_Game().gamemission ||
                (ours && info.fingerprint != D_GameFingerprint())) {
                sawOther = true;
                continue;
            }
            found = from;
            I_Printf("I_StartNetGame: found %s at %s\n", query.description.c_str(),
                     describe(from).c_str());
            return true;
        }
        drawLines({title, sawOther ? "A GAME NEARBY PLAYS ANOTHER GAME OR MOD"
                                   : "LOOKING FOR A GAME NEARBY..."},
                  {}, cancelHints());
        AT_Frame(); // (scripted tests)
        if (cancelPressed())
            return false;
        platform::system().sleepMicroseconds(10000);
    }
}

// The waiting room until the game starts: who is here; the host starts it
// with the confirm button once two or more are (or it starts when full);
// the back button cancels. Joining: a host not answering yet is asked
// again.
void waitForStart(const std::string& title, const std::vector<std::string>& info,
                  const NetGameSettings& wanted, int maxPlayers, const platform::NetAddress& server,
                  NetTransport* transport)
{
    const auto confirm = V_ConfirmButton() == PadGlyph::Cross ? platform::PadButton::South
                                                              : platform::PadButton::East;
    const NetConnectData data = connectData(maxPlayers);
    const std::string name = D_PlayerName();
    g_client.setTimeout(dropAfterMs());
    g_extras.attach(&g_client);
    g_extras.setIconStore(&D_IconStore());
    g_extras.setPlayer(D_PlayerId(), name, ownIcon());
    g_client.connect(transport, server, data, name, nowMs());
    I_Printf("I_StartNetGame: connecting (the player's name and id not logged)\n");
    auto hex = [](const Sha1Digest& digest) {
        char text[9];
        std::snprintf(text, sizeof(text), "%02x%02x%02x%02x", digest[0], digest[1], digest[2],
                      digest[3]);
        return std::string(text);
    };
    I_Printf("I_StartNetGame: WAD checksum %s, DEHACKED checksum %s\n", hex(data.wadSha1).c_str(),
             hex(data.dehSha1).c_str());
    int lastHere = -1;
    bool launched = false;
    bool ready = false;
    bool noAnswer = false;
    while (g_client.state() != NetClient::State::InGame) {
        quitIfAsked();
        const std::uint32_t now = nowMs();
        runNetwork(now);
        runBots(wanted, maxPlayers, now);
        if (g_hosting)
            logServer();
        if (g_client.state() == NetClient::State::Disconnected) {
            if (!g_hosting && g_client.rejectReason() == "No response from server") {
                // Not there yet: asked again (until cancelled).
                noAnswer = true;
                g_client.connect(transport, server, data, name, now);
            } else {
                const std::string why =
                    upper(g_client.rejectReason().empty() ? "THE HOST CLOSED THE GAME"
                                                          : g_client.rejectReason());
                drawLines({title, why});
                platform::system().sleepMicroseconds(3000000);
                g_client.disconnect();
                giveUp(why);
            }
        }
        const NetWaitData& wait = g_client.waitData();
        const bool here = g_client.hasWaitData();
        if (here && wait.numPlayers != lastHere) {
            lastHere = wait.numPlayers;
            I_Printf("I_StartNetGame: %d of %d players here\n", wait.numPlayers, wait.maxPlayers);
            for (int p = 0; p < wait.numPlayers && p < MAXPLAYERS; ++p)
                g_names[p] = wait.playerNames[static_cast<std::size_t>(p)];
        }
        const bool controller = here && wait.isController != 0;
        // A saved game continued: the start waits until each player has it.
        const bool saveSent = !g_hosting || g_savedGame.empty() || g_extrasServer.saveDelivered();
        if (g_client.state() == NetClient::State::WaitingLaunch && controller && !launched &&
            wait.numPlayers >= maxPlayers && g_hosting && saveSent) {
            g_client.launch(); // full: starts by itself
            launched = true;
        }
        if (g_client.state() == NetClient::State::WaitingStart && !ready) {
            g_client.startGame(wanted);
            ready = true;
        }

        const bool starting = launched || g_client.state() == NetClient::State::WaitingStart;
        const std::string chatNote = "IN THE GAME HOLD " +
                                     std::string(1, V_ButtonChar(PadGlyph::Select)) +
                                     " FOR QUICK CHAT";
        const std::vector<V_Hint> hints{
            {V_ConfirmButton(),
             !starting && controller && wait.numPlayers >= 2 && saveSent ? "START THE GAME" : ""},
            {V_BackButton(), "CANCEL"}};
        if (here) {
            // The cards (every place the game has), what is happening below.
            // (The game; the host's mode and map too: a player learns them as
            // the game starts.)
            std::string game = D_NetworkTitle();
            if (g_hosting) {
                static const char* const kModes[] = {"CO-OP", "DEATHMATCH", "ALTDEATH"};
                char map[16];
                if (D_Game().gamemode == commercial)
                    std::snprintf(map, sizeof(map), "MAP%02d", wanted.map);
                else
                    std::snprintf(map, sizeof(map), "E%dM%d", wanted.episode, wanted.map);
                game +=
                    std::string(", ") + kModes[std::clamp(wanted.deathmatch, 0, 2)] + ", " + map;
                if (!g_savedGame.empty())
                    game += ", SAVED GAME";
            }
            std::vector<std::string> topLines{title, game};
            topLines.insert(topLines.end(), info.begin(), info.end());
            std::vector<std::string> status;
            if (g_hosting && g_listing && !starting)
                status.push_back(listingNote());
            if (!saveSent) {
                int behind = -1;
                const int had = g_extrasServer.saveBehind(behind);
                std::string to;
                if (behind >= 0 && behind < MAXPLAYERS)
                    to = " TO " + upper(wait.playerNames[static_cast<std::size_t>(behind)]);
                status.push_back("SENDING THE SAVED GAME" + to + ": " + std::to_string(had) + "%");
            } else if (!g_hosting && g_extras.saveComing()) {
                status.push_back(g_extras.saveComplete()
                                     ? std::string("THE HOST CONTINUES A SAVED GAME")
                                     : "RECEIVING THE SAVED GAME: " +
                                           std::to_string(g_extras.saveProgress()) + "%");
            }
            if (wait.wadSha1 != data.wadSha1)
                status.emplace_back("THE HOST HAS OTHER WADS: MAY GO OUT OF SYNC");
            if (g_client.protocol() == NetProtocol::ChocolateDoom0)
                status.push_back("SERVER: " + upper(g_client.serverVersion()));
            if (starting)
                status.emplace_back("STARTING...");
            else if (!controller)
                status.emplace_back("THE HOST STARTS THE GAME");
            // (Doom's four at most: a server's 8 is its protocol's, for
            // Hexen and Strife.)
            const int places =
                std::clamp(std::max(wait.maxPlayers, wait.numPlayers), 1, MAXPLAYERS);
            drawWaitingRoom(topLines, wait, places, status, chatNote, hints);
        } else {
            std::vector<std::string> lines{title};
            lines.insert(lines.end(), info.begin(), info.end());
            lines.emplace_back(noAnswer ? "NO ANSWER FROM THE HOST YET" : "CONNECTING...");
            drawLines(lines, chatNote, hints);
        }
        AT_Frame(); // (scripted tests press the buttons)
        const std::uint32_t pressed = pressedButtons();
        if (cancelIn(pressed)) {
            leave();
            giveUp("cancelled");
        }
        if ((pressed & static_cast<std::uint32_t>(confirm)) && controller && !launched &&
            wait.numPlayers >= 2 && saveSent &&
            g_client.state() == NetClient::State::WaitingLaunch) {
            g_client.launch();
            launched = true;
        }
        platform::system().sleepMicroseconds(10000);
    }
    // The bots in the game too (they had the start as the host did; a
    // moment more at most).
    for (const std::uint32_t began = nowMs(); nowMs() - began < 2000;) {
        const bool all = std::all_of(g_netBots.begin(), g_netBots.end(), [](const auto& bot) {
            return bot->client.state() == NetClient::State::InGame;
        });
        if (all)
            break;
        runNetwork(nowMs());
        runBots(wanted, maxPlayers, nowMs());
        platform::system().sleepMicroseconds(2000);
    }
    // The names as the game numbers the players.
    const NetWaitData& wait = g_client.waitData();
    for (int p = 0; p < MAXPLAYERS; ++p)
        g_names[p] = p < wait.numPlayers ? wait.playerNames[static_cast<std::size_t>(p)] : "";
}

int playersArgument(const char* name, int p)
{
    const int players = p < myargc - 1 ? myargv[p + 1][0] - '0' : 0;
    if (players < 2 || players > MAXPLAYERS)
        I_Error("%s: the number of players must be 2 to %d", name, MAXPLAYERS);
    return players;
}

} // namespace

bool I_StartNetGame(const NetGameSettings& asked, NetGameSettings& settings)
{
    NetGameSettings wanted = asked;
    int hostPlayers = 0;
    const char* address = nullptr;
    bool find = false;
    if (const int p = M_CheckParm("-host"))
        hostPlayers = playersArgument("-host", p);
    else if (const int c = M_CheckParm("-connect"); c && c < myargc - 1)
        address = myargv[c + 1];
    else if (M_CheckParm("-join"))
        find = true;
    else {
        I_WifiCancel(); // (begun in the launcher for a network game not played)
        return false;
    }

    platform::Network* network = platform::network();
    if (!network)
        I_Error("Network play is not available on this platform");
    I_InitGraphics();
    I_SetPalette(W_CacheLumpNameAs<byte>("PLAYPAL", PU_CACHE));

    const bool local = M_CheckParm("-local") != 0;
    g_hosting = hostPlayers > 0;
    const std::string title = g_hosting
                                  ? (local ? "HOSTING AN AD-HOC GAME" : "HOSTING A WI-FI GAME")
                                  : (local ? "JOINING AN AD-HOC GAME" : "JOINING A WI-FI GAME");
    const std::uint16_t port = portArgument();
    auto connecting = [&title, local]() {
        drawLines({title, local                  ? "STARTING AD-HOC..."
                          : g_wifiTrying.empty() ? "CONNECTING TO THE NETWORK..."
                                                 : "CONNECTING TO " + upper(g_wifiTrying) + "..."},
                  {}, cancelHints());
        AT_Frame(); // (scripted tests)
        return !cancelPressed();
    };
    std::unique_ptr<platform::DatagramSocket> socket;
    if (local) {
        // Every console on the same port.
        socket = network->openLocal(port, connecting);
        if (!socket)
            giveUp("no ad hoc");
    } else {
        if (!connectWifi(*network, connecting))
            giveUp("no network connection");
        socket = network->openUdp(g_hosting ? port : 0);
        if (!socket)
            giveUp("cannot open a network socket");
    }
    g_socket = std::make_unique<SocketTransport>(std::move(socket));

    // Hosting a saved game (-loadgame): its save read now, its level the
    // one shown and announced.
    g_savedGame.clear();
    std::string savedName; // (announced: the save it continues)
    if (g_hosting && wanted.loadgame >= 0) {
        SaveSummary summary;
        if (!platform::saveStorage().read(wanted.loadgame, g_savedGame) ||
            !G_ReadSaveSummary(g_savedGame.data(), g_savedGame.size(), summary) ||
            g_savedGame.size() > NetSave::kMaxSize) {
            drawLines({title, "THE SAVED GAME CANNOT BE READ"});
            platform::system().sleepMicroseconds(3000000);
            giveUp("the saved game (slot " + std::to_string(wanted.loadgame) + ") cannot be read");
        }
        wanted.skill = summary.skill;
        wanted.episode = summary.episode;
        wanted.map = summary.map;
        savedName = summary.description;
        I_Printf("I_StartNetGame: continuing the saved game in slot %d, \"%s\" (%d bytes, %d "
                 "players in it)\n",
                 wanted.loadgame, summary.description.c_str(), static_cast<int>(g_savedGame.size()),
                 summary.numPlayers());
    } else {
        wanted.loadgame = -1;
    }

    if (g_hosting) {
        std::vector<std::string> info;
        platform::NetAddress self;
        if (!local && network->localAddress(self)) {
            self.port = port;
            info.push_back("ADDRESS " + describe(self));
            // (Listed: the listing's line says it, if it is needed.)
            if (!M_CheckParm("-public"))
                info.push_back("(INTERNET: FORWARD UDP PORT " + std::to_string(port) + ")");
        }
        I_Printf("I_StartNetGame: hosting for up to %d players%s%s\n", hostPlayers,
                 info.empty() ? "" : ", ", info.empty() ? "" : info[0].c_str());
        g_loopback = std::make_unique<NetLoopback>();
        std::vector<NetTransport*> transports{&g_loopback->server(), g_socket.get()};
        g_netBots.clear();
        for (const BotWanted& wanted : BOT_Wanted()) {
            g_netBots.push_back(std::make_unique<NetBot>());
            g_netBots.back()->name = wanted.name;
            g_netBots.back()->icon = wanted.icon;
            transports.push_back(&g_netBots.back()->loop.server());
        }
        g_server.init(transports, D_PlayerName() + "'s game");
        g_server.setTimeout(dropAfterMs());
        g_server.setRefuseOtherWads("THE HOST PLAYS ANOTHER GAME OR MOD");
        g_extrasServer.attach(&g_server);
        if (!g_savedGame.empty()) {
            // (Chocolate Doom cannot load our saves.)
            g_server.setOursOnly("This game continues a PSP DOOM saved game: only PSP DOOM "
                                 "players can join it");
            g_extrasServer.setSave(g_savedGame, g_socket.get());
        } else {
            g_server.setOursOnly("");
            g_extrasServer.setSave({}, nullptr);
        }
        NetGameInfo announced;
        announced.fingerprint = D_GameFingerprint();
        announced.mode = wanted.deathmatch;
        announced.skill = wanted.skill;
        // (0: the game has no episodes, MAPxx)
        announced.episode = D_Game().gamemode == commercial ? 0 : wanted.episode;
        announced.map = wanted.map;
        announced.title = D_NetworkTitle();
        announced.host = D_PlayerName();
        announced.saved = !g_savedGame.empty();
        announced.savedName = savedName;
        g_server.setQueryExtra(encodeExtra(announced));
        g_listing = !local && M_CheckParm("-public") != 0;
        if (g_listing) {
            platform::NetAddress master;
            g_noMaster =
                masterServerName().empty() || !parseAddress(*network, masterServerName(), master);
            if (!g_noMaster)
                g_server.setMaster(g_socket.get(), master);
            I_Printf("I_StartNetGame: listing on the internet (master server %s%s)\n",
                     masterServerName().c_str(), g_noMaster ? ": not found" : "");
        }
        waitForStart(title, info, wanted, hostPlayers, NetLoopback::address(),
                     &g_loopback->client());
    } else {
        platform::NetAddress server;
        if (find) {
            if (!findServer(network->broadcast(local, port), title.c_str(), server))
                giveUp("cancelled");
        } else if (!parseAddress(*network, address, server)) {
            giveUp("cannot find the host's address");
        }
        I_Printf("I_StartNetGame: joining %s\n", describe(server).c_str());
        // A host on the internet: its router let through by the master
        // server's hole punch, if it does not answer at once.
        if (!local && !privateAddress(server) && !masterServerName().empty()) {
            platform::NetAddress master;
            if (parseAddress(*network, masterServerName(), master))
                g_client.setHolePunch(master);
        }
        // (-maxplayers: joining an empty dedicated server, which takes the
        // first player's most.)
        const int most = std::clamp(M_ParmInt("-maxplayers", MAXPLAYERS), 2, MAXPLAYERS);
        waitForStart(title, {describe(server)}, wanted, most, server, g_socket.get());
    }

    settings = g_client.settings();
    // The host continues a saved game: every console loads its save. A
    // player without it (a Chocolate Doom host's: we cannot load its
    // saves) cannot play this game.
    if (settings.loadgame >= 0 && !g_hosting) {
        if (g_extras.saveComplete()) {
            g_savedGame = g_extras.save();
        } else {
            const std::string why = g_client.protocol() == NetProtocol::PspDoom1
                                        ? "THE HOST'S SAVED GAME DID NOT COME"
                                        : "THE HOST CONTINUES A SAVED GAME: ITS SAVES CANNOT "
                                          "BE LOADED HERE";
            drawLines({title, why});
            platform::system().sleepMicroseconds(3000000);
            leave();
            giveUp(why);
        }
    }
    g_playing = true;
    drawLines({"STARTING GAME..."});
    I_Printf("I_StartNetGame: %d players, this console is player %d (%s protocol)\n",
             settings.numPlayers, settings.consolePlayer + 1, NetProtocolName(g_client.protocol()));
    I_FlushLog(); // (the start can hang: the log says how far it came)
    return true;
}

void I_NetRun()
{
    if (!g_playing)
        return;
    const std::uint32_t now = nowMs();
    runNetwork(now);
    if (g_hosting)
        logServer();
    if (g_client.state() == NetClient::State::Disconnected) {
        const std::string& why = g_client.rejectReason();
        I_Printf("I_NetRun: %s\n", why.c_str());
        g_playing = false;
        endNetGame(why == "The server stopped answering" ? "LOST THE CONNECTION TO THE HOST"
                                                         : "THE HOST LEFT THE GAME");
    }
}

const std::vector<std::uint8_t>& I_NetSavedGame()
{
    return g_savedGame;
}

const std::string& I_WifiTrying()
{
    return g_wifiTrying;
}

bool I_WifiConnect(const std::function<bool()>& progress)
{
    platform::Network* network = platform::network();
    return network && connectWifi(*network, progress);
}

void I_WifiPrepare()
{
    platform::Network* network = platform::network();
    const int given = wifiArgument();
    const std::string remembered =
        given > 0 ? "CONNECTION " + std::to_string(given) : M_Settings().wifi_name;
    if (!network || (given <= 0 && M_Settings().wifi_ask) || remembered.empty() ||
        !g_wifiPreparing.empty() || network->connecting() == platform::Network::Connecting::Up)
        return;
    const int number = given > 0 ? given : network->connectionNumber(remembered);
    if (number > 0 && network->beginInternet(number)) {
        I_Printf("I_Net: Wi-Fi: connection %d, in the background\n", number);
        g_wifiPreparing = remembered;
        g_wifiPrepareFailed = false;
    }
}

std::string I_WifiStatus()
{
    platform::Network* network = platform::network();
    if (!network || g_wifiPreparing.empty())
        return {};
    switch (network->connecting()) {
    case platform::Network::Connecting::Yes:
        return "WI-FI: CONNECTING TO " + upper(g_wifiPreparing) + "...";
    case platform::Network::Connecting::Up:
        return "WI-FI: CONNECTED TO " + upper(g_wifiPreparing);
    case platform::Network::Connecting::Failed:
        g_wifiPrepareFailed = true;
        return "WI-FI: " + upper(g_wifiPreparing) + " DID NOT CONNECT";
    case platform::Network::Connecting::No:
        break;
    }
    return g_wifiPrepareFailed ? "WI-FI: " + upper(g_wifiPreparing) + " DID NOT CONNECT"
                               : std::string();
}

void I_WifiCancel()
{
    platform::Network* network = platform::network();
    const bool begun = !g_wifiPreparing.empty();
    g_wifiPreparing.clear();
    g_wifiPrepareFailed = false;
    // (Up, from a search too: not left on through a game without it.)
    if (network && (begun || network->connecting() != platform::Network::Connecting::No)) {
        I_Printf("I_Net: Wi-Fi: not needed after all: taken down\n");
        network->disconnect();
    }
}

int I_NetBotCount()
{
    return static_cast<int>(g_netBots.size());
}

int I_NetBotPlayer(int bot)
{
    if (bot < 0 || bot >= I_NetBotCount())
        return -1;
    const NetClient& client = g_netBots[static_cast<std::size_t>(bot)]->client;
    return client.state() == NetClient::State::InGame ? client.settings().consolePlayer : -1;
}

const char* I_NetBotName(int bot)
{
    return bot >= 0 && bot < I_NetBotCount()
               ? g_netBots[static_cast<std::size_t>(bot)]->name.c_str()
               : nullptr;
}

int I_NetWaitingPlayers()
{
    return g_client.hasWaitData() ? g_client.waitData().numPlayers : 0;
}

bool I_NetConnected()
{
    return g_playing;
}

namespace {
NetTiccmd toNet(const ticcmd_t& cmd)
{
    NetTiccmd net;
    net.forwardmove = cmd.forwardmove;
    net.sidemove = cmd.sidemove;
    net.angleturn = cmd.angleturn;
    net.buttons = cmd.buttons;
    net.consistancy = static_cast<unsigned>(cmd.consistancy) & 0xff;
    net.chatchar = cmd.chatchar;
    return net;
}
} // namespace

void I_NetSendBotTiccmd(int player, const ticcmd_t& cmd, int maketic)
{
    for (int i = 0; i < I_NetBotCount(); ++i)
        if (I_NetBotPlayer(i) == player)
            g_netBots[static_cast<std::size_t>(i)]->client.sendTiccmd(toNet(cmd), maketic, nowMs());
}

void I_NetSendTiccmd(const ticcmd_t& cmd, int maketic)
{
    NetTiccmd net;
    net.forwardmove = cmd.forwardmove;
    net.sidemove = cmd.sidemove;
    net.angleturn = cmd.angleturn;
    net.buttons = cmd.buttons;
    net.consistancy = static_cast<unsigned>(cmd.consistancy) & 0xff;
    net.chatchar = cmd.chatchar;
    g_client.sendTiccmd(net, maketic, nowMs());
}

bool I_NetTakeTic(ticcmd_t cmds[MAXPLAYERS], bool ingame[MAXPLAYERS])
{
    std::array<NetTiccmd, kNetMaxPlayers> net;
    std::array<bool, kNetMaxPlayers> in;
    if (!g_client.takeTic(net, in))
        return false;
    for (int i = 0; i < MAXPLAYERS; ++i) {
        const NetTiccmd& n = net[static_cast<std::size_t>(i)];
        ticcmd_t& cmd = cmds[i];
        cmd.forwardmove = static_cast<char>(n.forwardmove);
        cmd.sidemove = static_cast<char>(n.sidemove);
        cmd.angleturn = static_cast<short>(n.angleturn);
        cmd.consistancy = static_cast<short>(n.consistancy);
        cmd.chatchar = static_cast<byte>(n.chatchar);
        cmd.buttons = static_cast<byte>(n.buttons);
        ingame[i] = in[static_cast<std::size_t>(i)];
    }
    return true;
}

int I_NetOffsetMs()
{
    return g_playing ? g_client.offsetMs() : 0;
}

void I_QuitNetGame()
{
    if (!g_playing)
        return;
    I_Printf("I_QuitNetGame: leaving\n");
    leave();
}

void I_ShutdownNetwork()
{
    g_playing = false;
    g_hosting = false;
    g_socket.reset();
    g_netBots.clear();
    g_loopback.reset();
    if (platform::Network* network = platform::network())
        network->disconnect();
}

// --- The launcher's browser: Chocolate Doom's queries ---------------------------
//
// On this network: a query to everyone (broadcast) or one address, twice a
// second, each answer a game. On the internet: Chocolate Doom's master
// server (-masterserver, else master.chocolate-doom.org) lists the public
// servers (asked once a search, as Chocolate Doom's setup asks, and every
// half minute after); each is then asked directly (which is also its ping),
// again now and then while the list is shown.

namespace {
struct Browsed
{
    platform::NetAddress address;
    NetSource source = NetSource::Network;
    // Asked on its own (saved, or the master server's): else, by the
    // broadcast that found it.
    bool pinned = false;
    NetFound found;
    std::uint32_t heard = 0;
    bool answered = false;
    bool asked = false;
    std::uint32_t lastAsked = 0;
    int tries = 0; // (unanswered: given up after kServerTries)
    int order = 0; // when it first answered: its place in the list
};
int g_nextOrder = 0;
std::vector<Browsed> g_browsed;
platform::NetAddress g_browseAt;             // where it asks (this network)
std::vector<platform::NetAddress> g_savedAt; // the saved servers found
bool g_browsing = false;
bool g_browseLocal = false;
bool g_browseInternet = false; // (the master server's list asked for too)
platform::NetAddress g_master;
std::uint32_t g_lastAsked = 0; // (the broadcast)
bool g_askedOnce = false;
std::uint32_t g_masterLastAsked = 0;
bool g_masterAsked = false;
std::uint32_t g_searchStart = 0; // (I_BrowseStart, I_BrowseAgain)
// Nearby and this network: asked every second while a search is new (its
// first kSearchingMs), then every five (the list kept up to date); a game
// silent for kForgetAfterMs is gone.
constexpr std::uint32_t kSearchingMs = 6000;
constexpr std::uint32_t kAskWhileSearchingMs = 1000;
constexpr std::uint32_t kAskEveryMs = 5000;
constexpr std::uint32_t kForgetAfterMs = 12000;
// (The servers asked again every five seconds, forgotten after three
// unanswered; the master server every minute.)
constexpr std::uint32_t kMasterEveryMs = 60000;
constexpr std::uint32_t kServerRetryMs = 1000;
constexpr std::uint32_t kServerEveryMs = 5000;
constexpr int kServerTries = 5;
constexpr std::uint32_t kServerForgetMs = 17000;

void sendType(const platform::NetAddress& to, unsigned type)
{
    NetPacket packet;
    packet.writeU16(type);
    g_socket->send(to, packet.data(), packet.size());
}

Browsed* browsedAt(const platform::NetAddress& address)
{
    for (Browsed& b : g_browsed)
        if (b.address == address)
            return &b;
    return nullptr;
}
} // namespace

namespace {

// The saved servers, asked on their own (the list begins with them: one
// found again some other way stays SAVED).
void addSaved()
{
    for (const platform::NetAddress& at : g_savedAt)
        if (!browsedAt(at)) {
            Browsed b;
            b.address = at;
            b.source = NetSource::Saved;
            b.pinned = true;
            g_browsed.push_back(b);
        }
}

} // namespace

bool I_BrowseStart(bool local, const std::vector<std::string>& saved,
                   const std::function<bool()>& progress, std::string& why)
{
    platform::Network* network = platform::network();
    if (!network) {
        why = "NO NETWORK PLAY ON THIS SYSTEM";
        return false;
    }
    const std::uint16_t port = portArgument();
    std::unique_ptr<platform::DatagramSocket> socket;
    if (local) {
        socket = network->openLocal(port, progress);
        if (!socket) {
            why = "NO AD-HOC";
            return false;
        }
    } else {
        if (!connectWifi(*network, progress)) {
            why = "NO NETWORK CONNECTION";
            return false;
        }
        socket = network->openUdp(0);
        if (!socket) {
            why = "CANNOT OPEN A NETWORK SOCKET";
            network->disconnect();
            return false;
        }
    }
    g_browseAt = network->broadcast(local, port);
    g_savedAt.clear();
    g_browseInternet = false;
    std::string where = local ? "everyone nearby" : "this network";
    if (!local) {
        for (const std::string& address : saved) {
            platform::NetAddress at;
            if (parseAddress(*network, address, at))
                g_savedAt.push_back(at);
            else
                I_Printf("I_Browse: cannot find saved server %s\n", address.c_str());
        }
        where += ", " + std::to_string(g_savedAt.size()) + " saved servers";
        // (No master server, or none found: the rest asked all the same.)
        const std::string master = masterServerName();
        if (master.empty())
            I_Printf("I_Browse: no master server in doomargs.txt\n");
        else if (!parseAddress(*network, master, g_master))
            I_Printf("I_Browse: cannot find the master server %s\n", master.c_str());
        else {
            g_browseInternet = true;
            where += ", the internet (master server " + master + ", " + describe(g_master) + ")";
        }
    }
    g_socket = std::make_unique<SocketTransport>(std::move(socket));
    g_browsed.clear();
    addSaved();
    g_browsing = true;
    g_browseLocal = local;
    g_askedOnce = false;
    g_masterAsked = false;
    g_searchStart = nowMs();
    I_Printf("I_Browse: asking %s\n", where.c_str());
    return true;
}

void I_BrowsePoll()
{
    if (!g_browsing)
        return;
    const std::uint32_t now = nowMs();
    std::uint8_t buffer[4096];
    platform::NetAddress from;
    int size;
    while ((size = g_socket->receive(buffer, sizeof(buffer), from)) >= 0) {
        NetPacket packet(buffer, static_cast<std::size_t>(size));
        unsigned type = 0;
        if (!packet.readU16(type))
            continue;
        // The master server's list: the servers to ask.
        if (g_browseInternet && from == g_master) {
            if (type != kNetMasterQueryResponse)
                continue;
            std::string text;
            int listed = 0;
            while (packet.readSafeString(text)) {
                platform::NetAddress server;
                if (platform::Network* network = platform::network();
                    network && parseAddress(*network, text, server) && !browsedAt(server)) {
                    Browsed b;
                    b.address = server;
                    b.source = NetSource::Internet;
                    b.pinned = true;
                    g_browsed.push_back(b);
                }
                ++listed;
            }
            I_Printf("I_Browse: the master server lists %d servers\n", listed);
            continue;
        }
        NetQueryData query;
        if (type != kNetQueryResponse || !NetReadQueryData(packet, query))
            continue;
        Browsed* b = browsedAt(from);
        if (!b) {
            // (An answer to the broadcast.)
            b = &g_browsed.emplace_back();
            b->address = from;
            b->source = g_browseLocal ? NetSource::AdHoc : NetSource::Network;
        }
        NetFound found;
        found.source = b->source;
        found.address = g_browseLocal ? std::string() : describe(from);
        found.joined = query.numPlayers;
        found.players = query.maxPlayers;
        found.playing = query.serverState != 0;
        found.version = query.version;
        found.protocolKnown = query.protocol != NetProtocol::Unknown;
        if (!decodeExtra(packet, found.info)) {
            // A Chocolate Doom (or Crispy Doom...) server: its description,
            // and which game it plays.
            found.chocolate = true;
            found.info.title = upper(query.description);
            found.info.host = upper(query.description);
        }
        found.gamemode = query.gamemode;
        found.gamemission = query.gamemission;
        // (The round trip of the last query asked: its ping.)
        // (Its ping: the lowest round trip measured, the steadiest: a busy
        // moment does not count.)
        found.ping = b->asked ? std::max(1, static_cast<int>(now - b->lastAsked)) : 0;
        if (b->answered && b->found.ping > 0 && (found.ping == 0 || b->found.ping < found.ping))
            found.ping = b->found.ping;
        b->found = found;
        b->heard = now;
        if (!b->answered)
            b->order = ++g_nextOrder;
        b->answered = true;
        b->asked = false;
    }
    // Those asked on their own (saved, the master server's): one silent
    // too long is hidden and asked again as a new one; those the broadcast
    // found, forgotten.
    for (Browsed& b : g_browsed)
        if (b.pinned && b.answered && now - b.heard > kServerForgetMs) {
            b.answered = false;
            b.tries = 0;
        }
    g_browsed.erase(std::remove_if(g_browsed.begin(), g_browsed.end(),
                                   [now](const Browsed& b) {
                                       return !b.pinned && now - b.heard > kForgetAfterMs;
                                   }),
                    g_browsed.end());
    if (g_browseInternet && (!g_masterAsked || now - g_masterLastAsked >= kMasterEveryMs)) {
        sendType(g_master, kNetMasterQuery);
        // (Servers behind a router open themselves to us, as for
        // Chocolate Doom's setup.)
        sendType(g_master, kNetMasterNatHolePunchAll);
        g_masterLastAsked = now;
        g_masterAsked = true;
    }
    for (Browsed& b : g_browsed) {
        if (!b.pinned)
            continue;
        const std::uint32_t every = b.answered ? kServerEveryMs : kServerRetryMs;
        if ((b.answered || b.tries < kServerTries) &&
            (b.tries == 0 || now - b.lastAsked >= every)) {
            sendType(b.address, kNetQuery);
            b.lastAsked = now;
            b.asked = true;
            ++b.tries;
        }
    }
    const std::uint32_t every =
        now - g_searchStart < kSearchingMs ? kAskWhileSearchingMs : kAskEveryMs;
    if (!g_askedOnce || now - g_lastAsked >= every) {
        sendType(g_browseAt, kNetQuery);
        // (Each the broadcast found is asked again by it: its answer, its
        // ping.)
        for (Browsed& b : g_browsed)
            if (!b.pinned) {
                b.asked = true;
                b.lastAsked = now;
            }
        g_lastAsked = now;
        g_askedOnce = true;
    }
}

void I_BrowseAgain()
{
    g_browsed.clear();
    addSaved();
    g_askedOnce = false;
    g_masterAsked = false;
    g_searchStart = nowMs();
}

std::vector<NetFound> I_BrowseGames()
{
    // (A started game takes nobody.) In the order they first answered: asked all at once, the nearest
    // first, and kept so (the pings change as they are asked again; the
    // rows stay where they are, new ones below).
    std::vector<std::pair<int, NetFound>> ordered;
    for (const Browsed& b : g_browsed)
        if (b.answered && !b.found.playing)
            ordered.emplace_back(b.order, b.found);
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<NetFound> games;
    games.reserve(ordered.size());
    for (auto& [order, found] : ordered)
        games.push_back(std::move(found));
    return games;
}

void I_BrowseStop(bool stayConnected)
{
    if (!g_browsing)
        return;
    g_browsing = false;
    g_socket.reset();
    if (!stayConnected || g_browseLocal)
        if (platform::Network* network = platform::network())
            network->disconnect();
}

// --- On screen while playing ---------------------------------------------------------

std::string I_NetTrouble()
{
    // Silence this long is trouble (a level loading takes a second or two).
    constexpr std::uint32_t kTroubleMs = 2500;
    if (!G_Session().netgame || !g_playing)
        return {};
    const std::uint32_t now = nowMs();
    auto seconds = [](std::uint32_t ms) { return " " + std::to_string(ms / 1000) + "S"; };
    if (!g_hosting) {
        const std::uint32_t silent = now - g_client.lastHeard();
        return silent >= kTroubleMs ? "HOST NOT ANSWERING" + seconds(silent) : std::string();
    }
    std::string trouble;
    int quiet = 0;
    for (int p = 0; p < MAXPLAYERS; ++p) {
        if (p == G_Session().consoleplayer || !G_Session().playeringame[p])
            continue;
        const std::uint32_t silent = g_server.silenceOf(p, now);
        if (silent < kTroubleMs)
            continue;
        if (++quiet == 1) {
            const char* name = I_NetPlayerName(p);
            trouble = std::string("WAITING FOR ") +
                      (name ? name : "PLAYER " + std::to_string(p + 1)) + seconds(silent);
        }
    }
    if (quiet > 1)
        trouble += " (+" + std::to_string(quiet - 1) + ")";
    return trouble;
}

std::vector<std::string> I_NetStats()
{
    std::vector<std::string> lines;
    if (!M_Settings().net_stats || !G_Session().netgame || !g_playing || !g_socket)
        return lines;
    // Packets a second: counted over each second gone.
    static std::uint32_t since = 0, sentThen = 0, receivedThen = 0;
    static unsigned in = 0, out = 0;
    PER_GAME(since, sentThen, receivedThen, in, out);
    const std::uint32_t now = nowMs();
    if (now - since >= 1000) {
        const std::uint32_t span = std::max<std::uint32_t>(now - since, 1);
        if (since != 0) {
            out = static_cast<unsigned>((g_socket->sent - sentThen) * 1000ull / span);
            in = static_cast<unsigned>((g_socket->received - receivedThen) * 1000ull / span);
        }
        since = now;
        sentThen = g_socket->sent;
        receivedThen = g_socket->received;
    }
    // The round trip to the host (a joining player), or to each player
    // (the host); a Chocolate Doom game has none: the lag (this player's
    // commands to everyone's back, what the game waits for).
    auto ms = [](std::uint32_t ping) { return ping ? std::to_string(ping) + "MS" : "-"; };
    if (g_client.protocol() != NetProtocol::PspDoom1) {
        const int lag = g_client.averageLatency();
        lines.push_back("LAG " + (lag < 0 ? std::string("-") : std::to_string(lag) + "MS"));
    } else if (!g_hosting) {
        lines.push_back("HOST " + ms(g_extras.ping()));
    } else {
        for (int p = 0; p < MAXPLAYERS; ++p) {
            if (p == G_Session().consoleplayer || !G_Session().playeringame[p])
                continue;
            const char* name = I_NetPlayerName(p);
            lines.push_back((name ? std::string(name) : "PLAYER " + std::to_string(p + 1)) + " " +
                            ms(g_extrasServer.pingOf(p)));
        }
    }
    lines.push_back("IN " + std::to_string(in) + "/S  OUT " + std::to_string(out) + "/S");
    return lines;
}

std::string I_NetStatsLog()
{
    if (!G_Session().netgame || !g_playing || !g_socket)
        return {};
    // Packets a second since the last line, and the round trips.
    static std::uint32_t since = 0, sentThen = 0, receivedThen = 0;
    PER_GAME(since, sentThen, receivedThen);
    const std::uint32_t now = nowMs();
    const std::uint32_t span = std::max<std::uint32_t>(now - since, 1);
    std::string line;
    if (since != 0)
        line = "packets out " + std::to_string((g_socket->sent - sentThen) * 1000ull / span) +
               "/s, in " + std::to_string((g_socket->received - receivedThen) * 1000ull / span) +
               "/s";
    since = now;
    sentThen = g_socket->sent;
    receivedThen = g_socket->received;
    if (g_client.protocol() != NetProtocol::PspDoom1)
        line += ", lag " + std::to_string(g_client.averageLatency()) + " ms";
    else if (!g_hosting)
        line += ", host " + std::to_string(g_extras.ping()) + " ms";
    else
        for (int p = 0; p < MAXPLAYERS; ++p)
            if (p != G_Session().consoleplayer && G_Session().playeringame[p])
                line += ", player " + std::to_string(p + 1) + " " +
                        std::to_string(g_extrasServer.pingOf(p)) + " ms";
    return line;
}

const char* I_NetPlayerName(int player)
{
    static std::string names[MAXPLAYERS];
    PER_GAME(names);
    if (!G_Session().netgame || player < 0 || player >= MAXPLAYERS)
        return nullptr;
    names[player] = D_CleanName(g_names[player]);
    return names[player].empty() ? nullptr : names[player].c_str();
}

void I_NetSetPlayerName(int player, const std::string& name)
{
    if (player >= 0 && player < MAXPLAYERS)
        g_names[player] = name;
}

patch_t* I_NetPlayerIcon(int player)
{
    // Made once each, once whole (they arrive in the game's first seconds).
    static std::map<int, std::vector<std::uint8_t>> patches;
    PER_GAME(patches);
    if (!G_Session().netgame || player < 0 || player >= MAXPLAYERS)
        return nullptr;
    auto& patch = patches[player];
    if (patch.empty()) {
        const std::vector<std::uint8_t>* packed = g_extras.iconOf(player);
        // Offline (none come): a bot's own, this player's (YOUR ICON).
        static std::map<int, std::vector<std::uint8_t>> local;
        PER_GAME(local);
        if (!packed && (BOT_Icon(player) || player == G_Session().consoleplayer)) {
            const auto [made, first] = local.try_emplace(player); // (tried once)
            if (first)
                made->second = BOT_Icon(player) ? packedIcon(BOT_Icon(player)) : ownIcon();
            packed = &made->second;
        }
        PlayerIcon icon;
        if (!packed || !D_UnpackIcon(packed->data(), packed->size(), icon))
            return nullptr;
        patch = D_IconPatch(icon);
    }
    return reinterpret_cast<patch_t*>(patch.data());
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_browseAt, g_browsing, g_loopback, g_noMaster, g_askedOnce, g_lastAsked, g_nextOrder,
         g_savedGame, g_wifiTrying, g_browseLocal, g_searchStart, g_extrasServer, g_wifiPreparing,
         g_browseInternet, g_wifiPrepareFailed, g_names, g_client, g_extras, g_master, g_server,
         g_socket, g_browsed, g_hosting, g_listing, g_netBots, g_playing, g_savedAt,
         g_masterLastAsked, g_masterAsked);

} // namespace engine
