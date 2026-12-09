// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_structrw.c and
// net_common.c)
#include "net/net_structs.h"

#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace engine {

namespace {

struct ProtocolName
{
    NetProtocol protocol;
    const char* name;
};

// In order: the last one both sides know is used.
const ProtocolName kProtocolNames[] = {
    {NetProtocol::ChocolateDoom0, "CHOCOLATE_DOOM_0"},
    {NetProtocol::PspDoom1, "PSP_DOOM_1"},
};

NetProtocol protocolNamed(const std::string& name)
{
    for (const ProtocolName& entry : kProtocolNames)
        if (name == entry.name)
            return entry.protocol;
    return NetProtocol::Unknown;
}

bool readInt(NetPacket& packet, int& value)
{
    unsigned u = 0;
    if (!packet.readU8(u))
        return false;
    value = static_cast<int>(u);
    return true;
}

} // namespace

const char* NetProtocolName(NetProtocol protocol)
{
    for (const ProtocolName& entry : kProtocolNames)
        if (entry.protocol == protocol)
            return entry.name;
    return "UNKNOWN";
}

void NetWriteProtocolList(NetPacket& packet)
{
    packet.writeU8(sizeof(kProtocolNames) / sizeof(kProtocolNames[0]));
    for (const ProtocolName& entry : kProtocolNames)
        packet.writeString(entry.name);
}

NetProtocol NetReadProtocolList(NetPacket& packet)
{
    unsigned count = 0;
    if (!packet.readU8(count))
        return NetProtocol::Unknown;
    NetProtocol result = NetProtocol::Unknown;
    for (unsigned i = 0; i < count; ++i) {
        std::string name;
        if (!packet.readString(name))
            return NetProtocol::Unknown;
        if (const NetProtocol known = protocolNamed(name); known != NetProtocol::Unknown)
            result = known;
    }
    return result;
}

void NetWriteProtocol(NetPacket& packet, NetProtocol protocol)
{
    packet.writeString(NetProtocolName(protocol));
}

NetProtocol NetReadProtocol(NetPacket& packet)
{
    std::string name;
    if (!packet.readString(name))
        return NetProtocol::Unknown;
    return protocolNamed(name);
}

void NetWriteConnectData(NetPacket& packet, const NetConnectData& data)
{
    packet.writeU8(static_cast<unsigned>(data.gamemode));
    packet.writeU8(static_cast<unsigned>(data.gamemission));
    packet.writeU8(static_cast<unsigned>(data.lowresTurn));
    packet.writeU8(static_cast<unsigned>(data.drone));
    packet.writeU8(static_cast<unsigned>(data.maxPlayers));
    packet.writeU8(static_cast<unsigned>(data.isFreedoom));
    packet.writeBytes(data.wadSha1.data(), data.wadSha1.size());
    packet.writeBytes(data.dehSha1.data(), data.dehSha1.size());
    packet.writeU8(static_cast<unsigned>(data.playerClass));
}

bool NetReadConnectData(NetPacket& packet, NetConnectData& data)
{
    return readInt(packet, data.gamemode) && readInt(packet, data.gamemission) &&
           readInt(packet, data.lowresTurn) && readInt(packet, data.drone) &&
           readInt(packet, data.maxPlayers) && readInt(packet, data.isFreedoom) &&
           packet.readBytes(data.wadSha1.data(), data.wadSha1.size()) &&
           packet.readBytes(data.dehSha1.data(), data.dehSha1.size()) &&
           readInt(packet, data.playerClass);
}

void NetWriteSettings(NetPacket& packet, const NetGameSettings& settings)
{
    packet.writeU8(static_cast<unsigned>(settings.ticdup));
    packet.writeU8(static_cast<unsigned>(settings.extratics));
    packet.writeU8(static_cast<unsigned>(settings.deathmatch));
    packet.writeU8(static_cast<unsigned>(settings.nomonsters));
    packet.writeU8(static_cast<unsigned>(settings.fastMonsters));
    packet.writeU8(static_cast<unsigned>(settings.respawnMonsters));
    packet.writeU8(static_cast<unsigned>(settings.episode));
    packet.writeU8(static_cast<unsigned>(settings.map));
    packet.writeU8(static_cast<unsigned>(settings.skill));
    packet.writeU8(static_cast<unsigned>(settings.gameversion));
    packet.writeU8(static_cast<unsigned>(settings.lowresTurn));
    packet.writeU8(static_cast<unsigned>(settings.newSync));
    packet.writeU32(static_cast<unsigned>(settings.timelimit));
    packet.writeU8(static_cast<unsigned>(settings.loadgame));
    packet.writeU8(static_cast<unsigned>(settings.random));
    packet.writeU8(static_cast<unsigned>(settings.numPlayers));
    packet.writeU8(static_cast<unsigned>(settings.consolePlayer));
    for (int i = 0; i < settings.numPlayers && i < kNetMaxPlayers; ++i)
        packet.writeU8(static_cast<unsigned>(settings.playerClasses[static_cast<std::size_t>(i)]));
}

bool NetReadSettings(NetPacket& packet, NetGameSettings& settings)
{
    unsigned timelimit = 0;
    const bool read =
        readInt(packet, settings.ticdup) && readInt(packet, settings.extratics) &&
        readInt(packet, settings.deathmatch) && readInt(packet, settings.nomonsters) &&
        readInt(packet, settings.fastMonsters) && readInt(packet, settings.respawnMonsters) &&
        readInt(packet, settings.episode) && readInt(packet, settings.map) &&
        packet.readS8(settings.skill) && readInt(packet, settings.gameversion) &&
        readInt(packet, settings.lowresTurn) && readInt(packet, settings.newSync) &&
        packet.readU32(timelimit) && packet.readS8(settings.loadgame) &&
        readInt(packet, settings.random) && readInt(packet, settings.numPlayers) &&
        packet.readS8(settings.consolePlayer);
    if (!read)
        return false;
    settings.timelimit = static_cast<int>(timelimit);
    for (int i = 0; i < settings.numPlayers && i < kNetMaxPlayers; ++i)
        if (!readInt(packet, settings.playerClasses[static_cast<std::size_t>(i)]))
            return false;
    return true;
}

void NetWriteQueryData(NetPacket& packet, const NetQueryData& query)
{
    packet.writeString(query.version);
    packet.writeU8(static_cast<unsigned>(query.serverState));
    packet.writeU8(static_cast<unsigned>(query.numPlayers));
    packet.writeU8(static_cast<unsigned>(query.maxPlayers));
    packet.writeU8(static_cast<unsigned>(query.gamemode));
    packet.writeU8(static_cast<unsigned>(query.gamemission));
    packet.writeString(query.description);
    NetWriteProtocolList(packet);
}

bool NetReadQueryData(NetPacket& packet, NetQueryData& query)
{
    if (!packet.readSafeString(query.version) || !readInt(packet, query.serverState) ||
        !readInt(packet, query.numPlayers) || !readInt(packet, query.maxPlayers) ||
        !readInt(packet, query.gamemode) || !readInt(packet, query.gamemission) ||
        !packet.readSafeString(query.description))
        return false;
    // (Servers before Chocolate Doom 3.0 send no list.)
    query.protocol = NetReadProtocolList(packet);
    return true;
}

void NetWriteWaitData(NetPacket& packet, const NetWaitData& data)
{
    packet.writeU8(static_cast<unsigned>(data.numPlayers));
    packet.writeU8(static_cast<unsigned>(data.numDrones));
    packet.writeU8(static_cast<unsigned>(data.readyPlayers));
    packet.writeU8(static_cast<unsigned>(data.maxPlayers));
    packet.writeU8(static_cast<unsigned>(data.isController));
    packet.writeU8(static_cast<unsigned>(data.consolePlayer));
    for (int i = 0; i < data.numPlayers && i < kNetMaxPlayers; ++i) {
        packet.writeString(data.playerNames[static_cast<std::size_t>(i)]);
        packet.writeString(data.playerAddresses[static_cast<std::size_t>(i)]);
    }
    packet.writeBytes(data.wadSha1.data(), data.wadSha1.size());
    packet.writeBytes(data.dehSha1.data(), data.dehSha1.size());
    packet.writeU8(static_cast<unsigned>(data.isFreedoom));
}

bool NetReadWaitData(NetPacket& packet, NetWaitData& data)
{
    if (!readInt(packet, data.numPlayers) || !readInt(packet, data.numDrones) ||
        !readInt(packet, data.readyPlayers) || !readInt(packet, data.maxPlayers) ||
        !readInt(packet, data.isController) || !packet.readS8(data.consolePlayer))
        return false;
    for (int i = 0; i < data.numPlayers && i < kNetMaxPlayers; ++i) {
        std::string& name = data.playerNames[static_cast<std::size_t>(i)];
        std::string& address = data.playerAddresses[static_cast<std::size_t>(i)];
        if (!packet.readString(name) || name.size() >= kNetMaxPlayerName ||
            !packet.readString(address) || address.size() >= kNetMaxPlayerName)
            return false;
    }
    return packet.readBytes(data.wadSha1.data(), data.wadSha1.size()) &&
           packet.readBytes(data.dehSha1.data(), data.dehSha1.size()) &&
           readInt(packet, data.isFreedoom);
}

void NetWriteTicDiff(NetPacket& packet, const NetTicDiff& diff, bool lowresTurn)
{
    const NetTiccmd& cmd = diff.cmd;
    packet.writeU8(diff.diff);
    if (diff.diff & kNetTicdiffForward)
        packet.writeU8(static_cast<unsigned>(cmd.forwardmove));
    if (diff.diff & kNetTicdiffSide)
        packet.writeU8(static_cast<unsigned>(cmd.sidemove));
    if (diff.diff & kNetTicdiffTurn) {
        if (lowresTurn)
            packet.writeU8(static_cast<unsigned>(cmd.angleturn / 256));
        else
            packet.writeU16(static_cast<unsigned>(cmd.angleturn));
    }
    if (diff.diff & kNetTicdiffButtons)
        packet.writeU8(cmd.buttons);
    if (diff.diff & kNetTicdiffConsistancy)
        packet.writeU8(cmd.consistancy);
    if (diff.diff & kNetTicdiffChatchar)
        packet.writeU8(cmd.chatchar);
    if (diff.diff & kNetTicdiffRaven) {
        packet.writeU8(cmd.lookfly);
        packet.writeU8(cmd.arti);
    }
    if (diff.diff & kNetTicdiffStrife) {
        packet.writeU8(cmd.buttons2);
        packet.writeU16(cmd.inventory);
    }
}

bool NetReadTicDiff(NetPacket& packet, NetTicDiff& diff, bool lowresTurn)
{
    NetTiccmd& cmd = diff.cmd;
    if (!packet.readU8(diff.diff))
        return false;
    if ((diff.diff & kNetTicdiffForward) && !packet.readS8(cmd.forwardmove))
        return false;
    if ((diff.diff & kNetTicdiffSide) && !packet.readS8(cmd.sidemove))
        return false;
    if (diff.diff & kNetTicdiffTurn) {
        if (lowresTurn) {
            int turn = 0;
            if (!packet.readS8(turn))
                return false;
            cmd.angleturn = turn * 256;
        } else if (!packet.readS16(cmd.angleturn)) {
            return false;
        }
    }
    if ((diff.diff & kNetTicdiffButtons) && !packet.readU8(cmd.buttons))
        return false;
    if ((diff.diff & kNetTicdiffConsistancy) && !packet.readU8(cmd.consistancy))
        return false;
    if ((diff.diff & kNetTicdiffChatchar) && !packet.readU8(cmd.chatchar))
        return false;
    if ((diff.diff & kNetTicdiffRaven) && (!packet.readU8(cmd.lookfly) || !packet.readU8(cmd.arti)))
        return false;
    if ((diff.diff & kNetTicdiffStrife) &&
        (!packet.readU8(cmd.buttons2) || !packet.readU16(cmd.inventory)))
        return false;
    return true;
}

NetTicDiff NetMakeTicDiff(const NetTiccmd& from, const NetTiccmd& to)
{
    NetTicDiff diff;
    diff.cmd = to;
    if (from.forwardmove != to.forwardmove)
        diff.diff |= kNetTicdiffForward;
    if (from.sidemove != to.sidemove)
        diff.diff |= kNetTicdiffSide;
    if (from.angleturn != to.angleturn)
        diff.diff |= kNetTicdiffTurn;
    if (from.buttons != to.buttons)
        diff.diff |= kNetTicdiffButtons;
    if (from.consistancy != to.consistancy)
        diff.diff |= kNetTicdiffConsistancy;
    if (to.chatchar != 0)
        diff.diff |= kNetTicdiffChatchar;
    if (from.lookfly != to.lookfly || to.arti != 0)
        diff.diff |= kNetTicdiffRaven;
    if (from.buttons2 != to.buttons2 || to.inventory != 0)
        diff.diff |= kNetTicdiffStrife;
    return diff;
}

NetTiccmd NetApplyTicDiff(const NetTiccmd& from, const NetTicDiff& diff)
{
    NetTiccmd to = from;
    if (diff.diff & kNetTicdiffForward)
        to.forwardmove = diff.cmd.forwardmove;
    if (diff.diff & kNetTicdiffSide)
        to.sidemove = diff.cmd.sidemove;
    if (diff.diff & kNetTicdiffTurn)
        to.angleturn = diff.cmd.angleturn;
    if (diff.diff & kNetTicdiffButtons)
        to.buttons = diff.cmd.buttons;
    if (diff.diff & kNetTicdiffConsistancy)
        to.consistancy = diff.cmd.consistancy;
    to.chatchar = (diff.diff & kNetTicdiffChatchar) ? diff.cmd.chatchar : 0;
    if (diff.diff & kNetTicdiffRaven) {
        to.lookfly = diff.cmd.lookfly;
        to.arti = diff.cmd.arti;
    } else {
        to.arti = 0;
    }
    if (diff.diff & kNetTicdiffStrife) {
        to.buttons2 = diff.cmd.buttons2;
        to.inventory = diff.cmd.inventory;
    } else {
        to.inventory = 0;
    }
    return to;
}

void NetWriteFullTiccmd(NetPacket& packet, const NetFullTiccmd& cmd, bool lowresTurn)
{
    packet.writeU16(static_cast<unsigned>(cmd.latency));
    unsigned bits = 0;
    for (int i = 0; i < kNetMaxPlayers; ++i)
        if (cmd.playeringame[static_cast<std::size_t>(i)])
            bits |= 1U << i;
    packet.writeU8(bits);
    for (std::size_t i = 0; i < kNetMaxPlayers; ++i)
        if (cmd.playeringame[i])
            NetWriteTicDiff(packet, cmd.cmds[i], lowresTurn);
}

bool NetReadFullTiccmd(NetPacket& packet, NetFullTiccmd& cmd, bool lowresTurn)
{
    unsigned bits = 0;
    if (!packet.readS16(cmd.latency) || !packet.readU8(bits))
        return false;
    for (int i = 0; i < kNetMaxPlayers; ++i)
        cmd.playeringame[static_cast<std::size_t>(i)] = (bits & (1U << i)) != 0;
    for (std::size_t i = 0; i < kNetMaxPlayers; ++i)
        if (cmd.playeringame[i] && !NetReadTicDiff(packet, cmd.cmds[i], lowresTurn))
            return false;
    return true;
}

unsigned NetExpandTicNum(unsigned relative, unsigned low)
{
    const unsigned high = relative & ~0xffU;
    const unsigned l = relative & 0xffU;
    unsigned result = high | low;
    if (l < 0x40 && low > 0xb0)
        result -= 0x100;
    if (l > 0xb0 && low < 0x40)
        result += 0x100;
    return result;
}

std::string NetAddressText(const platform::NetAddress& address)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u:%u", address.bytes[0], address.bytes[1],
                  address.bytes[2], address.bytes[3], address.port);
    return text;
}

bool NetParseAddressText(const std::string& text, platform::NetAddress& address)
{
    // Four numbers 0-255 with dots between, a colon, a port 1-65535: no
    // more, no less.
    unsigned long parts[5] = {};
    const char* at = text.c_str();
    for (int i = 0; i < 5; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(*at)))
            return false;
        char* end = nullptr;
        parts[i] = std::strtoul(at, &end, 10);
        const char want = i < 3 ? '.' : i == 3 ? ':' : '\0';
        if (*end != want || parts[i] > (i < 4 ? 255UL : 65535UL))
            return false;
        at = end + 1;
    }
    if (parts[4] == 0)
        return false;
    address = platform::NetAddress();
    for (int i = 0; i < 4; ++i)
        address.bytes[i] = static_cast<std::uint8_t>(parts[i]);
    address.port = static_cast<std::uint16_t>(parts[4]);
    return true;
}

} // namespace engine
