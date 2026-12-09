// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_client.c)
//
// A player's side of Chocolate Doom's protocol: connecting to a server,
// the waiting room, the start, and the game's tic commands: ours sent as
// they are made (with the extra tics before them again, for packets
// lost), everyone's received as the server puts them together, asked for
// again when missing, and a clock nudged to keep pace with the others.
//
// Nothing blocks: connect() starts, run() (call it often, with the time)
// does the rest.
#pragma once

#include "net/net_connection.h"
#include "net/net_structs.h"
#include "net/net_transport.h"

#include <array>
#include <cstdint>
#include <deque>
#include <string>

namespace engine {

class NetClient
{
public:
    enum class State
    {
        Idle,
        Connecting,    // SYN sent every second, for kConnectTimeoutMs
        WaitingLaunch, // in the waiting room
        WaitingStart,  // launched: ready, waiting for the others
        InGame,
        Disconnected, // refused, lost, or left (rejectReason says)
    };
    static constexpr std::uint32_t kConnectTimeoutMs = 5000;

    // The program's version, as the server and other players see it.
    static const char* version();

    void connect(NetTransport* transport, const platform::NetAddress& server,
                 const NetConnectData& data, const std::string& playerName, std::uint32_t nowMs);
    void run(std::uint32_t nowMs);
    // Leaves: DISCONNECT until acknowledged (or given up); run() until
    // state() is Disconnected.
    void disconnect();

    State state() const { return state_; }
    // Why it was refused or lost ("" while all is well).
    const std::string& rejectReason() const { return rejectReason_; }
    NetProtocol protocol() const { return connection_.protocol(); }
    const std::string& serverVersion() const { return serverVersion_; }
    const platform::NetAddress& server() const { return server_; }

    // The waiting room, once the server has said.
    bool hasWaitData() const { return hasWaitData_; }
    const NetWaitData& waitData() const { return waitData_; }
    // The controller starts the game: everyone is told to get ready...
    void launch();
    // ...and each, ready, sends the settings (the controller's are used).
    void startGame(const NetGameSettings& settings);
    // Once in the game: its settings (this player's number included).
    const NetGameSettings& settings() const { return settings_; }

    // This player's command for tic `maketic`.
    void sendTiccmd(const NetTiccmd& cmd, int maketic, std::uint32_t nowMs);
    // The next tic's commands from the others, in order (this player's
    // own is not among them); false if it has not come yet.
    bool takeTic(std::array<NetTiccmd, kNetMaxPlayers>& cmds,
                 std::array<bool, kNetMaxPlayers>& ingame);
    // How far this player's clock is set ahead to keep pace (fixed point,
    // milliseconds: Chocolate Doom's offsetms).
    int offsetMs() const { return offsetMs_; }
    // The round trip of the last tic: ours sent to everyone's back.
    int latency() const { return lastLatency_; }
    // That round trip averaged over the last whole second (-1 before one
    // has passed): steadier to show than the last tic's.
    int averageLatency() const { return averageLatency_; }

    // The silence after which the server is given up on (30 s); kept
    // through connect().
    void setTimeout(std::uint32_t ms) { connection_.setTimeout(ms); }
    // When the server was last heard from.
    std::uint32_t lastHeard() const { return connection_.lastHeard(); }
    // Packets (for NET STATS).
    unsigned packetsIn() const { return packetsIn_; }
    unsigned packetsOut() const { return packetsOut_; }

    // A packet the client does not handle itself (PSP DOOM's extensions),
    // type without the reliable bit; read it from `packet`.
    using ExtensionHandler = void (*)(void* context, unsigned type, NetPacket& packet);
    void setExtensionHandler(ExtensionHandler handler, void* context)
    {
        extensionHandler_ = handler;
        extensionContext_ = context;
    }
    // A host on the internet behind a router: unanswered for 2 s as it
    // connects, the master server is asked (through the same transport, as
    // Chocolate Doom does) to have the host send this player a packet,
    // opening its router to it. Kept through connect(); none by default.
    void setHolePunch(const platform::NetAddress& master)
    {
        holePunchMaster_ = master;
        holePunch_ = true;
    }
    // Sends to the server (our extensions; only if the protocol is ours).
    void sendToServer(const NetPacket& packet, std::uint32_t nowMs);
    NetPacket& sendReliable(unsigned type) { return connection_.newReliable(type); }

private:
    struct Received
    {
        bool active = false;
        std::uint32_t resendTime = 0; // 0: none asked
        NetFullTiccmd cmd;
    };
    struct Sent
    {
        bool active = false;
        unsigned seq = 0;
        std::uint32_t time = 0;
        NetTicDiff cmd;
    };

    void send(const NetPacket& packet, std::uint32_t nowMs);
    void sendSyn(std::uint32_t nowMs);
    void parse(NetPacket& packet, std::uint32_t nowMs);
    void parseSyn(NetPacket& packet);
    void parseReject(NetPacket& packet);
    void parseWaitingData(NetPacket& packet);
    void parseLaunch(NetPacket& packet);
    void parseGameStart(NetPacket& packet);
    void parseGameData(NetPacket& packet, std::uint32_t nowMs);
    void parseResendRequest(NetPacket& packet, std::uint32_t nowMs);
    void sendTics(int start, int end, std::uint32_t nowMs);
    void sendGameDataAck(std::uint32_t nowMs);
    void sendResendRequest(int start, int end, std::uint32_t nowMs);
    void checkResends(std::uint32_t nowMs);
    void advanceWindow();
    void updateClockSync(unsigned seq, int remoteLatency, std::uint32_t nowMs);
    void lost(const std::string& why);

    NetTransport* transport_ = nullptr;
    platform::NetAddress server_;
    bool holePunch_ = false;
    platform::NetAddress holePunchMaster_;
    bool holePunchAsked_ = false; // (this connect)
    NetConnection connection_;
    State state_ = State::Idle;
    std::string rejectReason_;
    std::string serverVersion_;
    NetConnectData connectData_;
    std::string playerName_;
    std::uint32_t connectStart_ = 0;
    std::uint32_t lastSyn_ = 0;

    bool hasWaitData_ = false;
    NetWaitData waitData_;
    NetGameSettings settings_;

    NetTiccmd lastTiccmd_;
    std::array<Sent, kNetBackupTics> sendQueue_{};
    std::array<NetTiccmd, kNetMaxPlayers> recvBase_{};
    int recvStart_ = 0;
    std::array<Received, kNetBackupTics> recvWindow_{};
    struct TicSet
    {
        std::array<NetTiccmd, kNetMaxPlayers> cmds{};
        std::array<bool, kNetMaxPlayers> ingame{};
    };
    std::deque<TicSet> ready_;
    bool needAck_ = false;
    std::uint32_t gamedataRecvTime_ = 0;
    int lastLatency_ = 0;
    int averageLatency_ = -1;
    int latencySum_ = 0;
    int latencyCount_ = 0;
    std::uint32_t latencySince_ = 0;
    int offsetMs_ = 0;
    int lastError_ = 0;
    int cumulError_ = 0;
    unsigned packetsIn_ = 0;
    unsigned packetsOut_ = 0;
    ExtensionHandler extensionHandler_ = nullptr;
    void* extensionContext_ = nullptr;
};

} // namespace engine
