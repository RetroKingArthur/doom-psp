// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_defs.h and
// net_structrw.c)
//
// Chocolate Doom's network protocol (v3: "CHOCOLATE_DOOM_0"): the packet
// types and the structures they carry, read and written byte for byte as
// Chocolate Doom (and Crispy Doom) do, so this port plays with them.
//
// Every packet starts with its type (16 bits; the top bit marks a reliable
// packet, followed by its sequence byte). Ours (PSP DOOM's extensions:
// players' icons, IDs, pings, what a game plays) are types from
// kNetFirstExtension on, which Chocolate Doom's client and server ignore,
// and are sent only to those who named our protocol (kPspDoom1) when they
// connected or answered a query.
#pragma once

#include "net/net_packet.h"
#include "net/sha1.h"
#include "platform/Platform.h"

#include <array>
#include <cstdint>
#include <string>

namespace engine {

constexpr int kNetMaxPlayers = 8;     // the protocol's; Doom plays four
constexpr int kNetMaxNodes = 16;      // players and observers
constexpr int kNetMaxPlayerName = 30; // with its NUL
constexpr int kNetBackupTics = 128;
constexpr std::uint16_t kNetDefaultPort = 2342;

constexpr std::uint32_t kNetMagic = 1454104972U;
constexpr std::uint32_t kNetOldMagic = 3436803284U; // before Chocolate Doom 3.0
constexpr unsigned kNetReliable = 1U << 15;

// The protocols a program speaks, by name on the wire. Of those both sides
// know, the last in the list is used: PSP DOOM's (Chocolate Doom's, and
// our extensions) between two of ours, Chocolate Doom's with anyone else.
enum class NetProtocol
{
    ChocolateDoom0, // "CHOCOLATE_DOOM_0"
    PspDoom1,       // "PSP_DOOM_1": CHOCOLATE_DOOM_0 and our extensions
    Unknown,
};
const char* NetProtocolName(NetProtocol protocol);

enum NetPacketType : unsigned
{
    kNetSyn = 0,
    kNetAck, // (no longer used)
    kNetRejected,
    kNetKeepalive,
    kNetWaitingData,
    kNetGameStart,
    kNetGameData,
    kNetGameDataAck,
    kNetDisconnect,
    kNetDisconnectAck,
    kNetReliableAck,
    kNetGameDataResend,
    kNetConsoleMessage,
    kNetQuery,
    kNetQueryResponse,
    kNetLaunch,
    kNetNatHolePunch,
    // PSP DOOM's (kPspDoom1 only).
    kNetFirstExtension = 0x4000,
};

// Chocolate Doom's master server's packets (net_master_packet_type_t): a
// server listing itself (ADD, every 30 s; ADD_RESPONSE: 1 listed, 0 not),
// a browser asking for the list, and hole punching through a host's router
// (NAT_HOLE_PUNCH: to the master, the server's address, "a.b.c.d:port";
// from it, to the server, the address of who asked).
enum NetMasterPacketType : unsigned
{
    kNetMasterAdd = 0,
    kNetMasterAddResponse = 1,
    kNetMasterQuery = 2,
    kNetMasterQueryResponse = 3,
    kNetMasterNatHolePunch = 10,
    kNetMasterNatHolePunchAll = 11,
};
// An address as the master writes it ("a.b.c.d:port"), and read back
// (numbers only: false for anything else).
std::string NetAddressText(const platform::NetAddress& address);
bool NetParseAddressText(const std::string& text, platform::NetAddress& address);

// What a connecting player tells the server (SYN).
struct NetConnectData
{
    int gamemode = 0;    // GameMode_t
    int gamemission = 0; // GameMission_t
    int lowresTurn = 0;  // recording a vanilla demo: 8-bit turning
    int drone = 0;       // an observer
    int maxPlayers = 4;
    int isFreedoom = 0;
    Sha1Digest wadSha1{};
    Sha1Digest dehSha1{};
    int playerClass = 0; // (Hexen)
};

// The game's settings: the controller sends them to start, the server
// sends them to each player (with its number) as the game starts.
struct NetGameSettings
{
    int ticdup = 1;
    int extratics = 1;
    int deathmatch = 0;
    int episode = 1;
    int nomonsters = 0;
    int fastMonsters = 0;
    int respawnMonsters = 0;
    int map = 1;
    int skill = 2;
    int gameversion = 0; // Chocolate Doom's GameVersion_t
    int lowresTurn = 0;
    int newSync = 1;
    int timelimit = 0;
    int loadgame = -1;
    int random = 0; // (Strife)
    int numPlayers = 1;
    int consolePlayer = 0;
    std::array<int, kNetMaxPlayers> playerClasses{};
};

// One tic's commands as the protocol carries them: Doom's ticcmd_t, and
// Heretic's, Hexen's and Strife's fields (carried, unused here).
struct NetTiccmd
{
    int forwardmove = 0; // signed 8 bits
    int sidemove = 0;    // signed 8 bits
    int angleturn = 0;   // signed 16 bits
    unsigned buttons = 0;
    unsigned consistancy = 0; // 8 bits: x's low byte (Chocolate Doom's)
    unsigned chatchar = 0;
    unsigned lookfly = 0;
    unsigned arti = 0;
    unsigned buttons2 = 0;
    unsigned inventory = 0;
};

enum : unsigned
{
    kNetTicdiffForward = 1U << 0,
    kNetTicdiffSide = 1U << 1,
    kNetTicdiffTurn = 1U << 2,
    kNetTicdiffButtons = 1U << 3,
    kNetTicdiffConsistancy = 1U << 4,
    kNetTicdiffChatchar = 1U << 5,
    kNetTicdiffRaven = 1U << 6,
    kNetTicdiffStrife = 1U << 7,
};

// A tic's command as the change from the one before.
struct NetTicDiff
{
    unsigned diff = 0;
    NetTiccmd cmd;
};

// Every player's command for one tic, from the server.
struct NetFullTiccmd
{
    int latency = 0;
    unsigned seq = 0;
    std::array<bool, kNetMaxPlayers> playeringame{};
    std::array<NetTicDiff, kNetMaxPlayers> cmds{};
};

// A server's answer to a query (QUERY_RESPONSE).
struct NetQueryData
{
    std::string version;
    int serverState = 0; // 0 waiting for the start, 1 starting, 2 playing
    int numPlayers = 0;
    int maxPlayers = 0;
    int gamemode = 0;
    int gamemission = 0;
    std::string description;
    NetProtocol protocol = NetProtocol::Unknown; // the best both speak
};

// The waiting room, as the server shows it to each player.
struct NetWaitData
{
    int numPlayers = 0;
    int numDrones = 0;
    int readyPlayers = 0;
    int maxPlayers = 0;
    int isController = 0;  // this player starts the game
    int consolePlayer = 0; // this player's number (-1: an observer)
    std::array<std::string, kNetMaxPlayers> playerNames;
    std::array<std::string, kNetMaxPlayers> playerAddresses;
    Sha1Digest wadSha1{};
    Sha1Digest dehSha1{};
    int isFreedoom = 0;
};

void NetWriteProtocolList(NetPacket& packet);
// The last protocol of the list that this program speaks.
NetProtocol NetReadProtocolList(NetPacket& packet);
void NetWriteProtocol(NetPacket& packet, NetProtocol protocol);
NetProtocol NetReadProtocol(NetPacket& packet);

void NetWriteConnectData(NetPacket& packet, const NetConnectData& data);
bool NetReadConnectData(NetPacket& packet, NetConnectData& data);
void NetWriteSettings(NetPacket& packet, const NetGameSettings& settings);
bool NetReadSettings(NetPacket& packet, NetGameSettings& settings);
void NetWriteQueryData(NetPacket& packet, const NetQueryData& query);
bool NetReadQueryData(NetPacket& packet, NetQueryData& query);
void NetWriteWaitData(NetPacket& packet, const NetWaitData& data);
bool NetReadWaitData(NetPacket& packet, NetWaitData& data);

void NetWriteTicDiff(NetPacket& packet, const NetTicDiff& diff, bool lowresTurn);
bool NetReadTicDiff(NetPacket& packet, NetTicDiff& diff, bool lowresTurn);
// The change from `from` to `to`.
NetTicDiff NetMakeTicDiff(const NetTiccmd& from, const NetTiccmd& to);
// `from` changed by `diff` (a chat character and Raven's artifact and
// Strife's inventory last one tic: absent, they are 0).
NetTiccmd NetApplyTicDiff(const NetTiccmd& from, const NetTicDiff& diff);
void NetWriteFullTiccmd(NetPacket& packet, const NetFullTiccmd& cmd, bool lowresTurn);
bool NetReadFullTiccmd(NetPacket& packet, NetFullTiccmd& cmd, bool lowresTurn);

// A tic number's low byte back to the whole number, near `relative`
// (NET_ExpandTicNum).
unsigned NetExpandTicNum(unsigned relative, unsigned low);

} // namespace engine
