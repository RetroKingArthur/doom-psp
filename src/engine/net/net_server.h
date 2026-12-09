// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_server.c)
//
// The server of Chocolate Doom's protocol, as a hosting player runs it
// (its own player through a loopback, the others over the network): the
// waiting room (the first to connect, the controller, starts the game),
// then each tic every player's command put together and sent to each
// other player, asking again for what was lost.
#pragma once

#include "net/net_connection.h"
#include "net/net_structs.h"
#include "net/net_transport.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

class NetServer
{
public:
    enum class State
    {
        WaitingLaunch = 0, // the waiting room
        WaitingStart = 1,  // launched: waiting for every player to be ready
        InGame = 2,
    };

    // Starts afresh (no players), answering on `transports` (a loopback's
    // server end, a socket); `description` is what queries are told.
    void init(const std::vector<NetTransport*>& transports, const std::string& description);
    void run(std::uint32_t nowMs);
    // Tells every player it ends; run() until anyConnected() is false (or
    // a few seconds have passed).
    void shutdown();
    bool anyConnected() const;

    State state() const { return state_; }
    int numPlayers() const;

    // PSP DOOM's choices (Chocolate Doom's server has none of them):
    // what query answers carry after Chocolate Doom's fields (our
    // extension: which game, how it is set up; their readers stop before);
    void setQueryExtra(const std::vector<std::uint8_t>& extra) { queryExtra_ = extra; }
    // the silence after which a player is dropped (30 s);
    void setTimeout(std::uint32_t ms) { timeoutMs_ = ms; }
    // a PSP DOOM player whose WADs or patches are not the first player's
    // is refused with this message (the game would go out of sync; a
    // Chocolate Doom player is only warned, in its waiting room, as its
    // own server does). Empty: none refused.
    void setRefuseOtherWads(const std::string& message) { refuseOtherWads_ = message; }
    // only PSP DOOM players (a game continuing our saved game, which
    // Chocolate Doom cannot load): any other refused with this message.
    // Empty: anyone.
    void setOursOnly(const std::string& message) { oursOnly_ = message; }
    // Listed on the internet: registered with Chocolate Doom's master
    // server at `master` through `transport` (the socket players reach),
    // now and every 30 s as its servers do; its hole-punch requests
    // answered (a packet to who asked: the host's router then lets that
    // player's in). Its answer: listed, or not (it could not reach this
    // server: a router not forwarding the port); none in 10 s, NoAnswer.
    enum class MasterState
    {
        Off,
        Waiting,
        Listed,
        Refused,
        NoAnswer,
    };
    void setMaster(NetTransport* transport, const platform::NetAddress& master);
    MasterState masterState() const { return masterState_; }
    // What happened (players dropped, the start without one), for the log.
    std::vector<std::string> takeLog();
    // How long a player has been silent.
    std::uint32_t silenceOf(int player, std::uint32_t nowMs) const;
    const std::string& nameOf(int player) const;

    // PSP DOOM's extensions: a packet of a type this server does not know
    // from a client (its slot: clientOfPlayer/playerOfClient) whose
    // protocol is ours.
    using ExtensionHandler = void (*)(void* context, int client, unsigned type, NetPacket& packet);
    void setExtensionHandler(ExtensionHandler handler, void* context)
    {
        extensionHandler_ = handler;
        extensionContext_ = context;
    }
    // Sends to a client slot (if it is connected and speaks our protocol).
    void sendToClient(int client, const NetPacket& packet, std::uint32_t nowMs);
    bool clientIsOurs(int client) const;
    // The client slot of a player number, or -1.
    int clientOfPlayer(int player) const;
    // A connected client slot's transport (null: none), and when it
    // connected (0: none): another connection in the slot is another.
    const NetTransport* transportOfClient(int client) const;
    std::uint32_t connectedAt(int client) const;
    // A client slot's player number, or -1 (an observer, or not yet).
    int playerOfClient(int client) const;

private:
    struct Client
    {
        bool active = false;
        int playerNumber = -1;
        NetTransport* transport = nullptr;
        platform::NetAddress address;
        NetConnection connection;
        bool sentWaiting = false;
        std::uint32_t lastSend = 0;
        std::string name;
        bool ready = false;
        std::uint32_t connectTime = 0;
        std::uint32_t lastGamedataTime = 0;
        bool recordingLowres = false;
        unsigned sendseq = 0;
        std::vector<NetFullTiccmd> sendqueue; // kNetBackupTics, once connected
        unsigned acknowledged = 0;
        int maxPlayers = 0;
        bool drone = false;
        // Its game has begun: a command of its own came. (No tics go to a
        // player before: Chocolate Doom's client, still waiting for the
        // start, would take them as its own player's, the host's not in
        // the game: dropped, for that client, for good.)
        bool playing = false;
        Sha1Digest wadSha1{};
        Sha1Digest dehSha1{};
        int isFreedoom = 0;
        int playerClass = 0;
    };
    struct RecvSlot
    {
        bool active = false;
        int latency = 0;
        std::uint32_t resendTime = 0;
        NetTicDiff diff;
    };

    bool connected(const Client& client) const;
    void assignPlayers();
    int numReadyPlayers() const;
    int maxPlayers() const;
    int numDrones() const;
    int numClients() const;
    Client* controller();
    void sendWaitingData(Client& client, std::uint32_t nowMs);
    unsigned latestAcknowledged() const;
    void advanceWindow();
    Client* findClient(NetTransport* transport, const platform::NetAddress& address);
    void sendReject(NetTransport* transport, const platform::NetAddress& address,
                    const std::string& message);
    void sendRaw(NetTransport* transport, const platform::NetAddress& address,
                 const NetPacket& packet);
    void broadcastMessage(const std::string& message);
    void packet(NetTransport* transport, const platform::NetAddress& address, NetPacket& packet,
                std::uint32_t nowMs);
    void parseSyn(NetPacket& packet, Client* client, NetTransport* transport,
                  const platform::NetAddress& address, std::uint32_t nowMs);
    void parseLaunch(Client& client);
    void startGame(std::uint32_t nowMs);
    bool allNodesReady() const;
    void checkStartGame(std::uint32_t nowMs);
    void sendAllWaitingData(std::uint32_t nowMs);
    void parseGameStart(NetPacket& packet, Client& client, std::uint32_t nowMs);
    void sendResendRequest(Client& client, int start, int end, std::uint32_t nowMs);
    void checkResends(Client& client, std::uint32_t nowMs);
    void parseGameData(NetPacket& packet, Client& client, std::uint32_t nowMs);
    void parseGameDataAck(NetPacket& packet, Client& client);
    void sendTics(Client& client, unsigned start, unsigned end, std::uint32_t nowMs);
    void parseResendRequest(NetPacket& packet, Client& client, std::uint32_t nowMs);
    void sendQueryResponse(NetTransport* transport, const platform::NetAddress& address);
    void masterPacket(NetPacket& packet);
    void runMaster(std::uint32_t nowMs);
    void pumpSendQueue(Client& client, std::uint32_t nowMs);
    void checkDeadlock(Client& client, std::uint32_t nowMs);
    void gameEnded();
    void runClient(Client& client, std::uint32_t nowMs);
    bool validSettings(const NetGameSettings& settings) const;
    bool allOurs() const;

    std::vector<NetTransport*> transports_;
    std::string description_;
    State state_ = State::WaitingLaunch;
    bool initialized_ = false;
    std::array<Client, kNetMaxNodes> clients_;
    std::array<int, kNetMaxPlayers> players_{}; // client slots, -1: none
    int gamemode_ = 4;                          // indetermined
    int gamemission_ = 0;
    NetGameSettings settings_;
    unsigned recvStart_ = 0;
    std::vector<std::array<RecvSlot, kNetMaxPlayers>> recvWindow_; // kNetBackupTics
    ExtensionHandler extensionHandler_ = nullptr;
    void* extensionContext_ = nullptr;
    std::vector<std::uint8_t> queryExtra_;
    std::uint32_t timeoutMs_ = NetConnection::kTimeoutMs;
    std::string refuseOtherWads_;
    std::string oursOnly_;
    std::vector<std::string> log_;
    NetTransport* masterTransport_ = nullptr;
    platform::NetAddress master_;
    MasterState masterState_ = MasterState::Off;
    bool masterAsked_ = false;
    std::uint32_t masterFirst_ = 0; // the first ADD
    std::uint32_t masterLast_ = 0;  // the last
};

} // namespace engine
