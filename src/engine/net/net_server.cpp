// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_server.c and
// d_mode.c)
#include "net/net_server.h"

#include "net/net_client.h"

#include <climits>
#include <cstdio>

namespace engine {

namespace {

constexpr std::uint32_t kWaitingDataEveryMs = 1000;
constexpr std::uint32_t kResendAfterMs = 300;
constexpr std::uint32_t kDeadlockMs = 1000;

std::int32_t since(std::uint32_t nowMs, std::uint32_t thenMs)
{
    return static_cast<std::int32_t>(nowMs - thenMs);
}

// GameMode_t and GameMission_t as Chocolate Doom numbers them (ours match
// for Doom's).
enum
{
    kShareware = 0,
    kRegistered = 1,
    kCommercial = 2,
    kRetail = 3,
    kIndetermined = 4,
};
enum
{
    kDoom = 0,
    kDoom2 = 1,
    kPackTnt = 2,
    kPackPlut = 3,
    kPackChex = 4,
    kPackHacx = 5,
    kHeretic = 6,
    kHexen = 7,
    kStrife = 8,
};

struct ValidMode
{
    int mission;
    int mode;
    int episodes;
    int maps;
};
const ValidMode kValidModes[] = {
    {kPackChex, kRetail, 1, 5},      {kDoom, kShareware, 1, 9},
    {kDoom, kRegistered, 3, 9},      {kDoom, kRetail, 4, 9},
    {kDoom2, kCommercial, 1, 32},    {kPackTnt, kCommercial, 1, 32},
    {kPackPlut, kCommercial, 1, 32}, {kPackHacx, kCommercial, 1, 32},
    {kHeretic, kShareware, 1, 9},    {kHeretic, kRegistered, 3, 9},
    {kHeretic, kRetail, 5, 9},       {kHexen, kCommercial, 1, 60},
    {kStrife, kCommercial, 1, 34},
};

const ValidMode* modeOf(int mission, int mode)
{
    for (const ValidMode& valid : kValidModes)
        if (valid.mission == mission && valid.mode == mode)
            return &valid;
    return nullptr;
}

const char* missionName(int mission)
{
    static const char* const names[] = {"doom", "doom2",   "tnt",   "plutonia", "chex",
                                        "hacx", "heretic", "hexen", "strife"};
    return mission >= 0 && mission < 9 ? names[mission] : "none";
}

const char* modeName(int mode)
{
    static const char* const names[] = {"shareware", "registered", "commercial", "retail"};
    return mode >= 0 && mode < 4 ? names[mode] : "unknown";
}

// Doom's executables (GameVersion_t, exe_doom_1_2 to exe_chex).
bool validVersion(int mission, int version)
{
    if (mission == kDoom || mission == kDoom2 || mission == kPackTnt || mission == kPackPlut ||
        mission == kPackHacx || mission == kPackChex)
        return version >= 0 && version <= 9;
    if (mission == kHeretic)
        return version == 10;
    if (mission == kHexen)
        return version == 11 || version == 12;
    if (mission == kStrife)
        return version == 13 || version == 14;
    return false;
}

std::string addressText(const platform::NetAddress& address)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u:%u", address.bytes[0], address.bytes[1],
                  address.bytes[2], address.bytes[3], address.port);
    return text;
}

} // namespace

void NetServer::init(const std::vector<NetTransport*>& transports, const std::string& description)
{
    transports_ = transports;
    description_ = description;
    for (Client& client : clients_) {
        client.active = false;
        client.sendqueue.clear();
    }
    recvWindow_.assign(kNetBackupTics, {});
    assignPlayers();
    state_ = State::WaitingLaunch;
    gamemode_ = kIndetermined;
    initialized_ = true;
}

bool NetServer::connected(const Client& client) const
{
    return client.active && client.connection.state() == NetConnection::State::Connected;
}

bool NetServer::anyConnected() const
{
    for (const Client& client : clients_)
        if (client.active)
            return true;
    return false;
}

void NetServer::assignPlayers()
{
    int player = 0;
    for (std::size_t i = 0; i < clients_.size(); ++i) {
        Client& client = clients_[i];
        if (!connected(client))
            continue;
        if (!client.drone && player < kNetMaxPlayers) {
            players_[static_cast<std::size_t>(player)] = static_cast<int>(i);
            client.playerNumber = player;
            ++player;
        } else {
            client.playerNumber = -1;
        }
    }
    for (; player < kNetMaxPlayers; ++player)
        players_[static_cast<std::size_t>(player)] = -1;
}

int NetServer::numPlayers() const
{
    int result = 0;
    for (const int slot : players_)
        if (slot >= 0 && connected(clients_[static_cast<std::size_t>(slot)]))
            ++result;
    return result;
}

int NetServer::numReadyPlayers() const
{
    int result = 0;
    for (const Client& client : clients_)
        if (connected(client) && !client.drone && client.ready)
            ++result;
    return result;
}

int NetServer::maxPlayers() const
{
    for (const Client& client : clients_)
        if (connected(client))
            return client.maxPlayers;
    return kNetMaxPlayers;
}

int NetServer::numDrones() const
{
    int result = 0;
    for (const Client& client : clients_)
        if (connected(client) && client.drone)
            ++result;
    return result;
}

int NetServer::numClients() const
{
    int result = 0;
    for (const Client& client : clients_)
        if (connected(client))
            ++result;
    return result;
}

// The oldest player: the one who starts the game.
NetServer::Client* NetServer::controller()
{
    Client* best = nullptr;
    for (Client& client : clients_) {
        if (!connected(client) || client.drone)
            continue;
        if (!best || static_cast<std::int32_t>(client.connectTime - best->connectTime) < 0)
            best = &client;
    }
    return best;
}

bool NetServer::allOurs() const
{
    for (const Client& client : clients_)
        if (connected(client) && client.connection.protocol() != NetProtocol::PspDoom1)
            return false;
    return true;
}

bool NetServer::clientIsOurs(int client) const
{
    return client >= 0 && client < kNetMaxNodes &&
           connected(clients_[static_cast<std::size_t>(client)]) &&
           clients_[static_cast<std::size_t>(client)].connection.protocol() ==
               NetProtocol::PspDoom1;
}

const NetTransport* NetServer::transportOfClient(int client) const
{
    if (client < 0 || client >= kNetMaxNodes ||
        !connected(clients_[static_cast<std::size_t>(client)]))
        return nullptr;
    return clients_[static_cast<std::size_t>(client)].transport;
}

std::uint32_t NetServer::connectedAt(int client) const
{
    if (client < 0 || client >= kNetMaxNodes ||
        !connected(clients_[static_cast<std::size_t>(client)]))
        return 0;
    return clients_[static_cast<std::size_t>(client)].connectTime;
}

int NetServer::clientOfPlayer(int player) const
{
    if (player < 0 || player >= kNetMaxPlayers)
        return -1;
    return players_[static_cast<std::size_t>(player)];
}

int NetServer::playerOfClient(int client) const
{
    if (client < 0 || client >= kNetMaxNodes ||
        !connected(clients_[static_cast<std::size_t>(client)]))
        return -1;
    return clients_[static_cast<std::size_t>(client)].playerNumber;
}

void NetServer::sendToClient(int client, const NetPacket& packet, std::uint32_t nowMs)
{
    if (clientIsOurs(client))
        clients_[static_cast<std::size_t>(client)].connection.send(packet, nowMs);
}

void NetServer::sendWaitingData(Client& client, std::uint32_t nowMs)
{
    assignPlayers();
    Client* control = controller();
    NetWaitData data;
    data.numPlayers = numPlayers();
    data.numDrones = numDrones();
    data.readyPlayers = numReadyPlayers();
    data.maxPlayers = maxPlayers();
    data.isController = &client == control ? 1 : 0;
    data.consolePlayer = client.playerNumber;
    // The controller's WADs, which everyone is compared with.
    const Client& source = control ? *control : client;
    data.wadSha1 = source.wadSha1;
    data.dehSha1 = source.dehSha1;
    data.isFreedoom = source.isFreedoom;
    for (int i = 0; i < data.numPlayers; ++i) {
        const Client& player =
            clients_[static_cast<std::size_t>(players_[static_cast<std::size_t>(i)])];
        data.playerNames[static_cast<std::size_t>(i)] =
            player.name.substr(0, kNetMaxPlayerName - 1);
        data.playerAddresses[static_cast<std::size_t>(i)] =
            addressText(player.address).substr(0, kNetMaxPlayerName - 1);
    }
    NetPacket packet;
    packet.writeU16(kNetWaitingData);
    NetWriteWaitData(packet, data);
    client.connection.send(packet, nowMs);
}

unsigned NetServer::latestAcknowledged() const
{
    unsigned low = UINT_MAX;
    for (const Client& client : clients_)
        if (connected(client) && client.acknowledged < low)
            low = client.acknowledged;
    return low;
}

void NetServer::advanceWindow()
{
    if (numPlayers() <= 0)
        return;
    const unsigned low = latestAcknowledged();
    while (recvStart_ < low) {
        // Only once every player's command for the first tic is here.
        bool complete = true;
        for (std::size_t i = 0; i < kNetMaxPlayers; ++i) {
            const int slot = players_[i];
            if (slot < 0 || !connected(clients_[static_cast<std::size_t>(slot)]))
                continue;
            if (!recvWindow_[0][i].active) {
                complete = false;
                break;
            }
        }
        if (!complete)
            break;
        recvWindow_.erase(recvWindow_.begin());
        recvWindow_.emplace_back();
        ++recvStart_;
    }
}

NetServer::Client* NetServer::findClient(NetTransport* transport,
                                         const platform::NetAddress& address)
{
    for (Client& client : clients_)
        if (client.active && client.transport == transport && client.address == address)
            return &client;
    return nullptr;
}

void NetServer::sendRaw(NetTransport* transport, const platform::NetAddress& address,
                        const NetPacket& packet)
{
    transport->send(address, packet.data(), packet.size());
}

void NetServer::sendReject(NetTransport* transport, const platform::NetAddress& address,
                           const std::string& message)
{
    NetPacket packet;
    packet.writeU16(kNetRejected);
    packet.writeString(message);
    sendRaw(transport, address, packet);
}

void NetServer::broadcastMessage(const std::string& message)
{
    for (Client& client : clients_)
        if (connected(client))
            client.connection.newReliable(kNetConsoleMessage).writeString(message);
}

void NetServer::parseSyn(NetPacket& packet, Client* client, NetTransport* transport,
                         const platform::NetAddress& address, std::uint32_t nowMs)
{
    unsigned magic = 0;
    if (!packet.readU32(magic))
        return;
    if (magic == kNetOldMagic) {
        sendReject(transport, address,
                   std::string("You are using an old client version that is not supported by "
                               "this server. This server is running ") +
                       NetClient::version() + ".");
        return;
    }
    if (magic != kNetMagic)
        return;
    std::string clientVersion;
    if (!packet.readString(clientVersion))
        return;
    // Any program can join that shares a protocol with us.
    const NetProtocol protocol = NetReadProtocolList(packet);
    if (protocol == NetProtocol::Unknown) {
        sendReject(transport, address,
                   std::string("Version mismatch: server version is: ") + NetClient::version() +
                       "; client is: " + clientVersion +
                       ". No common compatible protocol could be negotiated.");
        return;
    }
    NetConnectData data;
    if (!NetReadConnectData(packet, data))
        return;
    if (!modeOf(data.gamemission, data.gamemode) || data.maxPlayers > kNetMaxPlayers)
        return;
    std::string name;
    if (!packet.readString(name))
        return;

    // A player already taken in asking again (our answer lost on the way;
    // it is sent again, reliably): nothing more, even once the game has
    // launched. (Chocolate Doom's server turns it away then; but its game
    // launches only when its controller says, ours as soon as it is full:
    // a player whose answer was lost was refused, and the game waited 30 s
    // for it.)
    if (client && client->active &&
        client->connection.state() != NetConnection::State::Disconnected)
        return;
    if (state_ != State::WaitingLaunch) {
        sendReject(transport, address, "Server is not currently accepting connections");
        return;
    }
    if (!oursOnly_.empty() && protocol != NetProtocol::PspDoom1) {
        sendReject(transport, address, oursOnly_);
        return;
    }
    assignPlayers();
    const int players = numPlayers();
    if ((!data.drone && players >= maxPlayers()) || numClients() >= kNetMaxNodes) {
        sendReject(transport, address, "Server is full!");
        return;
    }
    // The first player decides which game this is.
    if (players == 0 && !data.drone) {
        gamemode_ = data.gamemode;
        gamemission_ = data.gamemission;
    }
    // Between PSP DOOM players: the same WADs and patches, or no game.
    if (players > 0 && !refuseOtherWads_.empty() && protocol == NetProtocol::PspDoom1) {
        const Client* first = controller();
        if (first && first->connection.protocol() == NetProtocol::PspDoom1 &&
            (first->wadSha1 != data.wadSha1 || first->dehSha1 != data.dehSha1)) {
            sendReject(transport, address, refuseOtherWads_);
            return;
        }
    }
    if (data.gamemode != gamemode_ || data.gamemission != gamemission_) {
        char message[128];
        std::snprintf(message, sizeof(message),
                      "Game mismatch: server is %s (%s), client is %s (%s)",
                      missionName(gamemission_), modeName(gamemode_), missionName(data.gamemission),
                      modeName(data.gamemode));
        sendReject(transport, address, message);
        return;
    }
    if (!client) {
        for (Client& free : clients_) {
            if (!free.active) {
                client = &free;
                break;
            }
        }
        if (!client)
            return;
    } else if (client->connection.state() == NetConnection::State::Disconnected) {
        client->active = false; // just left: may come again at once
    }
    if (client->active)
        return; // (a SYN again: the answer is reliable, it will come)

    client->active = true;
    client->connectTime = nowMs;
    client->transport = transport;
    client->address = address;
    client->connection.initServer(transport, address, protocol, nowMs);
    client->connection.setTimeout(timeoutMs_);
    client->sentWaiting = false;
    client->sendseq = 0;
    client->acknowledged = 0;
    client->ready = false;
    client->lastGamedataTime = 0;
    client->sendqueue.assign(kNetBackupTics, NetFullTiccmd());
    for (NetFullTiccmd& cmd : client->sendqueue)
        cmd.seq = UINT_MAX; // (none: Chocolate Doom fills it with 0xff)
    client->wadSha1 = data.wadSha1;
    client->dehSha1 = data.dehSha1;
    client->isFreedoom = data.isFreedoom;
    client->maxPlayers = data.maxPlayers;
    client->name = name;
    client->recordingLowres = data.lowresTurn != 0;
    client->drone = data.drone != 0;
    client->playerClass = data.playerClass;

    // Another WAD directory or patches than the first player's: told in
    // the log (its waiting room warns the player, as Chocolate Doom does).
    if (const Client* first = controller(); first && first != client) {
        if (first->wadSha1 != client->wadSha1)
            log_.push_back("'" + name + "' (" + clientVersion + ") has other WADs than '" +
                           first->name + "'");
        if (first->dehSha1 != client->dehSha1)
            log_.push_back("'" + name + "' (" + clientVersion +
                           ") has other DEHACKED patches than '" + first->name + "'");
    }
    NetPacket& reply = client->connection.newReliable(kNetSyn);
    reply.writeString(NetClient::version());
    NetWriteProtocol(reply, protocol);
}

void NetServer::parseLaunch(Client& client)
{
    if (&client != controller() || state_ != State::WaitingLaunch)
        return;
    assignPlayers();
    const int players = numPlayers();
    for (Client& other : clients_)
        if (connected(other))
            other.connection.newReliable(kNetLaunch).writeU8(static_cast<unsigned>(players));
    state_ = State::WaitingStart;
}

void NetServer::startGame(std::uint32_t nowMs)
{
    assignPlayers();
    // A player recording a vanilla demo: everyone turns as coarsely.
    settings_.lowresTurn = 0;
    for (const int slot : players_)
        if (slot >= 0 && clients_[static_cast<std::size_t>(slot)].recordingLowres)
            settings_.lowresTurn = 1;
    settings_.numPlayers = numPlayers();
    for (std::size_t i = 0; i < kNetMaxPlayers; ++i)
        settings_.playerClasses[i] =
            players_[i] >= 0 ? clients_[static_cast<std::size_t>(players_[i])].playerClass : 0;
    for (Client& client : clients_) {
        if (!connected(client))
            continue;
        client.lastGamedataTime = nowMs;
        client.playing = false;
        NetGameSettings settings = settings_;
        settings.consolePlayer = client.playerNumber;
        NetWriteSettings(client.connection.newReliable(kNetGameStart), settings);
    }
    state_ = State::InGame;
    recvWindow_.assign(kNetBackupTics, {});
    recvStart_ = 0;
}

bool NetServer::allNodesReady() const
{
    for (const Client& client : clients_)
        if (connected(client) && !client.ready)
            return false;
    return true;
}

void NetServer::checkStartGame(std::uint32_t nowMs)
{
    if (allNodesReady())
        startGame(nowMs);
}

void NetServer::sendAllWaitingData(std::uint32_t nowMs)
{
    for (Client& client : clients_)
        if (connected(client) && client.ready)
            sendWaitingData(client, nowMs);
}

bool NetServer::validSettings(const NetGameSettings& settings) const
{
    if (settings.ticdup <= 0 || settings.extratics < 0 || settings.deathmatch < 0 ||
        settings.deathmatch > 2 || settings.skill < -1 || settings.skill > 4 ||
        !validVersion(gamemission_, settings.gameversion))
        return false;
    // Only PSP DOOM players: the maps beyond the original games' (Sigil's
    // episodes, a mod's own) too.
    if (allOurs())
        return settings.episode >= 1 && settings.episode <= 9 && settings.map >= 1 &&
               settings.map <= 99;
    const ValidMode* mode = modeOf(gamemission_, gamemode_);
    return mode && settings.episode >= 1 && settings.episode <= mode->episodes &&
           settings.map >= 1 && settings.map <= mode->maps;
}

void NetServer::parseGameStart(NetPacket& packet, Client& client, std::uint32_t nowMs)
{
    if (state_ != State::WaitingStart)
        return;
    if (&client == controller()) {
        NetGameSettings settings;
        if (!NetReadSettings(packet, settings) || !validSettings(settings))
            return;
        settings_ = settings;
    }
    client.ready = true;
    checkStartGame(nowMs);
    sendAllWaitingData(nowMs);
}

void NetServer::sendResendRequest(Client& client, int start, int end, std::uint32_t nowMs)
{
    NetPacket packet;
    packet.writeU16(kNetGameDataResend);
    packet.writeU32(static_cast<unsigned>(start));
    packet.writeU8(static_cast<unsigned>(end - start + 1));
    client.connection.send(packet, nowMs);
    for (int i = start; i <= end; ++i) {
        const int index = i - static_cast<int>(recvStart_);
        if (index < 0 || index >= kNetBackupTics)
            continue;
        recvWindow_[static_cast<std::size_t>(index)][static_cast<std::size_t>(client.playerNumber)]
            .resendTime = nowMs;
    }
}

void NetServer::checkResends(Client& client, std::uint32_t nowMs)
{
    const auto player = static_cast<std::size_t>(client.playerNumber);
    int resendStart = -1;
    int resendEnd = -1;
    for (int i = 0; i < kNetBackupTics; ++i) {
        const RecvSlot& slot = recvWindow_[static_cast<std::size_t>(i)][player];
        const bool needResend = !slot.active && slot.resendTime != 0 &&
                                since(nowMs, slot.resendTime) > static_cast<int>(kResendAfterMs);
        if (needResend) {
            if (resendStart < 0)
                resendStart = i;
            resendEnd = i;
        } else if (resendStart >= 0) {
            sendResendRequest(client, static_cast<int>(recvStart_) + resendStart,
                              static_cast<int>(recvStart_) + resendEnd, nowMs);
            resendStart = -1;
        }
    }
    if (resendStart >= 0)
        sendResendRequest(client, static_cast<int>(recvStart_) + resendStart,
                          static_cast<int>(recvStart_) + resendEnd, nowMs);
}

void NetServer::parseGameData(NetPacket& packet, Client& client, std::uint32_t nowMs)
{
    if (state_ != State::InGame || client.drone || client.playerNumber < 0)
        return;
    const auto player = static_cast<std::size_t>(client.playerNumber);
    unsigned ackLow = 0;
    unsigned seqLow = 0;
    unsigned numTics = 0;
    if (!packet.readU8(ackLow) || !packet.readU8(seqLow) || !packet.readU8(numTics))
        return;
    const unsigned ackseq = NetExpandTicNum(recvStart_, ackLow);
    const unsigned seq = NetExpandTicNum(recvStart_, seqLow);
    for (unsigned i = 0; i < numTics; ++i) {
        NetTicDiff diff;
        int latency = 0;
        if (!packet.readS16(latency) || !NetReadTicDiff(packet, diff, settings_.lowresTurn != 0))
            return;
        const long long index =
            static_cast<long long>(seq) + i - static_cast<long long>(recvStart_);
        if (index < 0 || index >= kNetBackupTics)
            continue;
        RecvSlot& slot = recvWindow_[static_cast<std::size_t>(index)][player];
        slot.active = true;
        slot.diff = diff;
        slot.latency = latency;
        client.lastGamedataTime = nowMs;
        client.playing = true;
    }
    if (ackseq > client.acknowledged)
        client.acknowledged = ackseq;
    // Tics missing before this packet's: ask for them.
    long long resendEnd = static_cast<long long>(seq) - static_cast<long long>(recvStart_);
    if (resendEnd <= 0)
        return;
    if (resendEnd >= kNetBackupTics)
        resendEnd = kNetBackupTics - 1;
    long long index = resendEnd - 1;
    long long resendStart = resendEnd;
    while (index >= 0) {
        const RecvSlot& slot = recvWindow_[static_cast<std::size_t>(index)][player];
        if (slot.active || slot.resendTime != 0)
            break;
        resendStart = index;
        --index;
    }
    if (resendStart < resendEnd)
        sendResendRequest(client, static_cast<int>(recvStart_ + resendStart),
                          static_cast<int>(recvStart_ + resendEnd - 1), nowMs);
}

void NetServer::parseGameDataAck(NetPacket& packet, Client& client)
{
    unsigned low = 0;
    if (state_ != State::InGame || !packet.readU8(low))
        return;
    const unsigned ackseq = NetExpandTicNum(recvStart_, low);
    if (ackseq > client.acknowledged)
        client.acknowledged = ackseq;
}

void NetServer::sendTics(Client& client, unsigned start, unsigned end, std::uint32_t nowMs)
{
    NetPacket packet;
    packet.writeU16(kNetGameData);
    packet.writeU8(start & 0xff);
    packet.writeU8(end - start + 1);
    for (unsigned i = start; i <= end; ++i) {
        const NetFullTiccmd& cmd = client.sendqueue[i % kNetBackupTics];
        if (cmd.seq != i)
            return; // (Chocolate Doom stops with an error: this cannot happen)
        NetWriteFullTiccmd(packet, cmd, settings_.lowresTurn != 0);
    }
    client.connection.send(packet, nowMs);
}

void NetServer::parseResendRequest(NetPacket& packet, Client& client, std::uint32_t nowMs)
{
    unsigned start = 0;
    unsigned numTics = 0;
    if (!packet.readU32(start) || !packet.readU8(numTics) || numTics == 0)
        return;
    const unsigned last = start + numTics - 1;
    for (unsigned i = start; i <= last; ++i)
        if (client.sendqueue[i % kNetBackupTics].seq != i)
            return; // not here any more (or a spoofed request): ignored
    sendTics(client, start, last, nowMs);
}

void NetServer::sendQueryResponse(NetTransport* transport, const platform::NetAddress& address)
{
    NetQueryData query;
    query.version = NetClient::version();
    query.serverState = static_cast<int>(state_);
    query.numPlayers = numPlayers();
    query.maxPlayers = maxPlayers();
    query.gamemode = gamemode_;
    query.gamemission = gamemission_;
    query.description = description_;
    NetPacket reply;
    reply.writeU16(kNetQueryResponse);
    NetWriteQueryData(reply, query);
    reply.writeBytes(queryExtra_.data(), queryExtra_.size());
    sendRaw(transport, address, reply);
}

void NetServer::setMaster(NetTransport* transport, const platform::NetAddress& master)
{
    masterTransport_ = transport;
    master_ = master;
    masterState_ = MasterState::Waiting;
    masterAsked_ = false;
}

void NetServer::runMaster(std::uint32_t nowMs)
{
    if (!masterTransport_)
        return;
    // (Chocolate Doom's MASTER_REFRESH_PERIOD: 30 s.)
    constexpr std::uint32_t kRefreshMs = 30000, kAnswerMs = 10000;
    if (!masterAsked_ || nowMs - masterLast_ >= kRefreshMs) {
        NetPacket add;
        add.writeU16(kNetMasterAdd);
        sendRaw(masterTransport_, master_, add);
        if (!masterAsked_)
            masterFirst_ = nowMs;
        masterAsked_ = true;
        masterLast_ = nowMs;
    }
    if (masterState_ == MasterState::Waiting && nowMs - masterFirst_ >= kAnswerMs) {
        masterState_ = MasterState::NoAnswer;
        log_.emplace_back("no answer from the master server");
    }
}

void NetServer::masterPacket(NetPacket& packet)
{
    unsigned type = 0;
    if (!packet.readU16(type))
        return;
    if (type == kNetMasterAddResponse) {
        unsigned result = 0;
        if (!packet.readU16(result))
            return;
        const MasterState now = result ? MasterState::Listed : MasterState::Refused;
        if (now != masterState_)
            log_.emplace_back(result ? "listed on the master server"
                                     : "the master server did not list this server (it could "
                                       "not reach it: is the port forwarded?)");
        masterState_ = now;
    } else if (type == kNetMasterNatHolePunch) {
        // A player behind the internet asks through the master: a packet
        // to it opens this side's router to its.
        std::string text;
        platform::NetAddress to;
        if (!packet.readString(text) || !NetParseAddressText(text, to))
            return;
        NetPacket punch;
        punch.writeU16(kNetNatHolePunch);
        sendRaw(masterTransport_, to, punch);
        log_.push_back("hole punch to " + text + " (asked through the master server)");
    }
}

void NetServer::packet(NetTransport* transport, const platform::NetAddress& address,
                       NetPacket& packet, std::uint32_t nowMs)
{
    if (masterTransport_ && transport == masterTransport_ && address == master_) {
        masterPacket(packet);
        return;
    }
    Client* client = findClient(transport, address);
    unsigned type = 0;
    if (!packet.readU16(type))
        return;
    if (type == kNetSyn) {
        parseSyn(packet, client, transport, address, nowMs);
    } else if (type == kNetQuery) {
        sendQueryResponse(transport, address);
    } else if (!client) {
        // (Only from a client.)
    } else if (client->connection.handle(packet, type, nowMs)) {
        // the connection's own
    } else {
        switch (type) {
        case kNetGameStart:
            parseGameStart(packet, *client, nowMs);
            break;
        case kNetLaunch:
            parseLaunch(*client);
            break;
        case kNetGameData:
            parseGameData(packet, *client, nowMs);
            break;
        case kNetGameDataAck:
            parseGameDataAck(packet, *client);
            break;
        case kNetGameDataResend:
            parseResendRequest(packet, *client, nowMs);
            break;
        default:
            if (type >= kNetFirstExtension &&
                client->connection.protocol() == NetProtocol::PspDoom1 && extensionHandler_)
                extensionHandler_(extensionContext_, static_cast<int>(client - clients_.data()),
                                  type, packet);
            break;
        }
    }
}

void NetServer::pumpSendQueue(Client& client, std::uint32_t nowMs)
{
    // A player not acknowledging: wait for it to catch up.
    if (client.sendseq - latestAcknowledged() > 40)
        return;
    const long long recvIndex =
        static_cast<long long>(client.sendseq) - static_cast<long long>(recvStart_);
    if (recvIndex < 0 || recvIndex >= kNetBackupTics)
        return;
    const auto& window = recvWindow_[static_cast<std::size_t>(recvIndex)];
    const int self = static_cast<int>(&client - clients_.data());
    int others = 0;
    for (std::size_t i = 0; i < kNetMaxPlayers; ++i) {
        const int slot = players_[i];
        if (slot == self || slot < 0 || !connected(clients_[static_cast<std::size_t>(slot)]))
            continue;
        if (!window[i].active)
            return; // not every other player's command yet
        ++others;
    }
    // Alone: do not run far ahead of it.
    if (others == 0 && client.sendseq > recvStart_ + 10)
        return;
    NetFullTiccmd cmd;
    cmd.seq = client.sendseq;
    cmd.latency = 0;
    for (std::size_t i = 0; i < kNetMaxPlayers; ++i) {
        const int slot = players_[i];
        if (slot == self || slot < 0 || !window[i].active) {
            cmd.playeringame[i] = false;
            continue;
        }
        cmd.playeringame[i] = true;
        cmd.cmds[i] = window[i].diff;
        if (window[i].latency > cmd.latency)
            cmd.latency = window[i].latency;
    }
    client.sendqueue[client.sendseq % kNetBackupTics] = cmd;
    const unsigned start = client.sendseq >= static_cast<unsigned>(settings_.extratics)
                               ? client.sendseq - static_cast<unsigned>(settings_.extratics)
                               : 0;
    sendTics(client, start, client.sendseq, nowMs);
    ++client.sendseq;
}

// Nothing from a player for a second: it may be waiting for tics we lost,
// as we wait for its: ask for its next, and send ours again.
void NetServer::checkDeadlock(Client& client, std::uint32_t nowMs)
{
    if (client.drone || since(nowMs, client.lastGamedataTime) <= static_cast<int>(kDeadlockMs))
        return;
    const auto player = static_cast<std::size_t>(client.playerNumber);
    int i = 0;
    for (; i < kNetBackupTics; ++i) {
        if (!recvWindow_[static_cast<std::size_t>(i)][player].active) {
            sendResendRequest(client, static_cast<int>(recvStart_) + i,
                              static_cast<int>(recvStart_) + i + 5, nowMs);
            client.lastGamedataTime = nowMs;
            break;
        }
    }
    if (i < kNetBackupTics && client.sendseq > client.acknowledged)
        sendTics(client, client.acknowledged, client.sendseq - 1, nowMs);
}

void NetServer::gameEnded()
{
    state_ = State::WaitingLaunch;
    gamemode_ = kIndetermined;
    for (Client& client : clients_)
        if (client.active)
            client.connection.disconnect();
}

void NetServer::runClient(Client& client, std::uint32_t nowMs)
{
    client.connection.run(nowMs);
    if (client.connection.state() == NetConnection::State::Disconnected &&
        client.connection.reason() == NetConnection::Reason::Timeout) {
        broadcastMessage("Client '" + client.name + "' timed out and disconnected");
        log_.push_back("player " + std::to_string(client.playerNumber + 1) + " dropped out (" +
                       client.name + ", silent " + std::to_string(timeoutMs_ / 1000) + " s)");
    }
    if (client.connection.state() == NetConnection::State::Disconnected) {
        client.active = false;
        client.sendqueue.clear();
        // A player gone while the game starts: Chocolate Doom's server
        // calls the start off (everyone disconnected); ours starts with
        // those left.
        if (state_ == State::WaitingStart && !client.drone)
            log_.push_back("the game starts without player " +
                           std::to_string(client.playerNumber + 1) + " (" + client.name + ")");
        if (numPlayers() <= 0)
            gameEnded();
    }
    if (!connected(client))
        return;
    if (state_ == State::WaitingLaunch) {
        if (!client.sentWaiting ||
            since(nowMs, client.lastSend) > static_cast<int>(kWaitingDataEveryMs)) {
            sendWaitingData(client, nowMs);
            client.sentWaiting = true;
            client.lastSend = nowMs;
        }
    }
    if (state_ == State::InGame) {
        // (A drone sends nothing: it watches from the start.)
        if (client.playing || client.drone)
            pumpSendQueue(client, nowMs);
        checkDeadlock(client, nowMs);
    }
}

void NetServer::run(std::uint32_t nowMs)
{
    if (!initialized_)
        return;
    std::uint8_t buffer[4096];
    for (NetTransport* transport : transports_) {
        platform::NetAddress from;
        int size;
        while ((size = transport->receive(buffer, sizeof(buffer), from)) >= 0) {
            NetPacket received(buffer, static_cast<std::size_t>(size));
            packet(transport, from, received, nowMs);
        }
    }
    for (Client& client : clients_)
        if (client.active)
            runClient(client, nowMs);
    runMaster(nowMs);
    switch (state_) {
    case State::WaitingLaunch:
        break;
    case State::WaitingStart:
        checkStartGame(nowMs);
        break;
    case State::InGame:
        advanceWindow();
        for (const int slot : players_)
            if (slot >= 0 && connected(clients_[static_cast<std::size_t>(slot)]))
                checkResends(clients_[static_cast<std::size_t>(slot)], nowMs);
        break;
    }
}

std::vector<std::string> NetServer::takeLog()
{
    std::vector<std::string> log;
    log.swap(log_);
    return log;
}

std::uint32_t NetServer::silenceOf(int player, std::uint32_t nowMs) const
{
    const int slot = clientOfPlayer(player);
    if (slot < 0 || !connected(clients_[static_cast<std::size_t>(slot)]))
        return 0;
    return nowMs - clients_[static_cast<std::size_t>(slot)].connection.lastHeard();
}

const std::string& NetServer::nameOf(int player) const
{
    static const std::string none;
    const int slot = clientOfPlayer(player);
    return slot >= 0 ? clients_[static_cast<std::size_t>(slot)].name : none;
}

void NetServer::shutdown()
{
    for (Client& client : clients_)
        if (client.active)
            client.connection.disconnect();
}

} // namespace engine
