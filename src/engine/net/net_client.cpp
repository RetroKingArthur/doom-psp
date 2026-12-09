// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_client.c)
#include "net/net_client.h"

#include <cstdint>
#include <utility>

namespace engine {

namespace {

constexpr std::uint32_t kSynEveryMs = 1000;
constexpr std::uint32_t kResendAfterMs = 300;
constexpr std::uint32_t kDeadlockMs = 1000;
constexpr std::uint32_t kAckAfterMs = 200;

std::int32_t since(std::uint32_t nowMs, std::uint32_t thenMs)
{
    return static_cast<std::int32_t>(nowMs - thenMs);
}

} // namespace

const char* NetClient::version()
{
    return "PSP DOOM 1";
}

void NetClient::connect(NetTransport* transport, const platform::NetAddress& server,
                        const NetConnectData& data, const std::string& playerName,
                        std::uint32_t nowMs)
{
    // (Field by field: the windows are large for a PSP's stack.)
    rejectReason_.clear();
    serverVersion_.clear();
    hasWaitData_ = false;
    waitData_ = NetWaitData();
    settings_ = NetGameSettings();
    lastTiccmd_ = NetTiccmd();
    sendQueue_.fill(Sent());
    recvBase_.fill(NetTiccmd());
    recvStart_ = 0;
    recvWindow_.fill(Received());
    ready_.clear();
    needAck_ = false;
    gamedataRecvTime_ = 0;
    lastLatency_ = 0;
    averageLatency_ = -1;
    latencySum_ = 0;
    latencyCount_ = 0;
    latencySince_ = 0;
    offsetMs_ = 0;
    lastError_ = 0;
    cumulError_ = 0;
    packetsIn_ = 0;
    packetsOut_ = 0;
    transport_ = transport;
    server_ = server;
    connectData_ = data;
    playerName_ = playerName;
    connection_.initClient(transport, server, NetProtocol::Unknown, nowMs);
    state_ = State::Connecting;
    connectStart_ = nowMs;
    holePunchAsked_ = false;
    sendSyn(nowMs);
}

void NetClient::send(const NetPacket& packet, std::uint32_t nowMs)
{
    ++packetsOut_;
    connection_.send(packet, nowMs);
}

void NetClient::sendToServer(const NetPacket& packet, std::uint32_t nowMs)
{
    if (state_ != State::Idle && state_ != State::Disconnected &&
        connection_.protocol() == NetProtocol::PspDoom1)
        send(packet, nowMs);
}

void NetClient::sendSyn(std::uint32_t nowMs)
{
    NetPacket packet;
    packet.writeU16(kNetSyn);
    packet.writeU32(kNetMagic);
    packet.writeString(version());
    NetWriteProtocolList(packet);
    NetWriteConnectData(packet, connectData_);
    packet.writeString(playerName_);
    send(packet, nowMs);
    lastSyn_ = nowMs;
}

void NetClient::lost(const std::string& why)
{
    state_ = State::Disconnected;
    if (rejectReason_.empty())
        rejectReason_ = why;
}

void NetClient::run(std::uint32_t nowMs)
{
    if (state_ == State::Idle || state_ == State::Disconnected)
        return;
    std::uint8_t buffer[4096];
    platform::NetAddress from;
    int size;
    while ((size = transport_->receive(buffer, sizeof(buffer), from)) >= 0) {
        // Only the server's.
        if (from != server_)
            continue;
        NetPacket packet(buffer, static_cast<std::size_t>(size));
        parse(packet, nowMs);
        if (state_ == State::Disconnected)
            return;
    }
    if (state_ == State::Connecting) {
        if (since(nowMs, connectStart_) > static_cast<std::int32_t>(kConnectTimeoutMs)) {
            lost("No response from server");
            return;
        }
        if (since(nowMs, lastSyn_) > static_cast<std::int32_t>(kSynEveryMs))
            sendSyn(nowMs);
        // (Chocolate Doom's: unanswered after 2 s, a hole punch asked.)
        if (holePunch_ && !holePunchAsked_ && since(nowMs, connectStart_) > 2000) {
            NetPacket ask;
            ask.writeU16(kNetMasterNatHolePunch);
            ask.writeString(NetAddressText(server_));
            transport_->send(holePunchMaster_, ask.data(), ask.size());
            holePunchAsked_ = true;
        }
    }
    connection_.run(nowMs);
    if (connection_.state() == NetConnection::State::Disconnected ||
        connection_.state() == NetConnection::State::DisconnectedSleep) {
        if (connection_.reason() == NetConnection::Reason::Timeout)
            lost("The server stopped answering");
        else if (connection_.reason() == NetConnection::Reason::Remote)
            lost("Disconnected from server");
        else
            lost("");
        return;
    }
    if (state_ == State::InGame) {
        advanceWindow();
        checkResends(nowMs);
    }
}

void NetClient::disconnect()
{
    if (state_ == State::Idle || state_ == State::Disconnected)
        return;
    if (state_ == State::Connecting) {
        state_ = State::Disconnected;
        return;
    }
    connection_.disconnect();
}

void NetClient::launch()
{
    connection_.newReliable(kNetLaunch);
}

void NetClient::startGame(const NetGameSettings& settings)
{
    lastTiccmd_ = NetTiccmd();
    NetWriteSettings(connection_.newReliable(kNetGameStart), settings);
}

void NetClient::parse(NetPacket& packet, std::uint32_t nowMs)
{
    unsigned type = 0;
    if (!packet.readU16(type))
        return;
    ++packetsIn_;
    if (connection_.handle(packet, type, nowMs))
        return;
    switch (type) {
    case kNetSyn:
        parseSyn(packet);
        break;
    case kNetRejected:
        parseReject(packet);
        break;
    case kNetWaitingData:
        parseWaitingData(packet);
        break;
    case kNetLaunch:
        parseLaunch(packet);
        break;
    case kNetGameStart:
        parseGameStart(packet);
        break;
    case kNetGameData:
        parseGameData(packet, nowMs);
        break;
    case kNetGameDataResend:
        parseResendRequest(packet, nowMs);
        break;
    case kNetConsoleMessage:
        // (Chocolate Doom prints it; nothing here needs it.)
        break;
    default:
        if (type >= kNetFirstExtension && connection_.protocol() == NetProtocol::PspDoom1 &&
            extensionHandler_)
            extensionHandler_(extensionContext_, type, packet);
        break;
    }
}

void NetClient::parseSyn(NetPacket& packet)
{
    std::string version;
    if (!packet.readSafeString(version))
        return;
    const NetProtocol protocol = NetReadProtocol(packet);
    if (protocol == NetProtocol::Unknown || state_ != State::Connecting)
        return;
    connection_.setState(NetConnection::State::Connected);
    connection_.setProtocol(protocol);
    serverVersion_ = version;
    state_ = State::WaitingLaunch;
}

void NetClient::parseReject(NetPacket& packet)
{
    std::string message;
    if (!packet.readSafeString(message))
        return;
    if (connection_.state() == NetConnection::State::Connecting) {
        connection_.setState(NetConnection::State::Disconnected);
        connection_.setReason(NetConnection::Reason::Remote);
        rejectReason_ = message;
        state_ = State::Disconnected;
    }
}

void NetClient::parseWaitingData(NetPacket& packet)
{
    NetWaitData data;
    if (!NetReadWaitData(packet, data))
        return;
    if (data.numPlayers > data.maxPlayers || data.readyPlayers > data.numPlayers ||
        data.maxPlayers > kNetMaxPlayers)
        return; // insane
    if (data.consolePlayer < 0 || data.consolePlayer >= data.numPlayers)
        return; // (not an observer: a player's number)
    waitData_ = std::move(data);
    hasWaitData_ = true;
}

void NetClient::parseLaunch(NetPacket& packet)
{
    unsigned players = 0;
    if (state_ != State::WaitingLaunch || !packet.readU8(players))
        return;
    waitData_.numPlayers = static_cast<int>(players);
    state_ = State::WaitingStart;
}

void NetClient::parseGameStart(NetPacket& packet)
{
    NetGameSettings settings;
    if (!NetReadSettings(packet, settings) || state_ != State::WaitingStart)
        return;
    if (settings.numPlayers > kNetMaxPlayers || settings.consolePlayer < 0 ||
        settings.consolePlayer >= settings.numPlayers)
        return; // insane
    settings_ = settings;
    state_ = State::InGame;
    recvWindow_.fill(Received());
    recvStart_ = 0;
    recvBase_.fill(NetTiccmd());
    sendQueue_.fill(Sent());
    ready_.clear();
}

void NetClient::sendGameDataAck(std::uint32_t nowMs)
{
    NetPacket packet;
    packet.writeU16(kNetGameDataAck);
    packet.writeU8(static_cast<unsigned>(recvStart_) & 0xff);
    send(packet, nowMs);
    needAck_ = false;
}

void NetClient::sendTics(int start, int end, std::uint32_t nowMs)
{
    if (state_ == State::Disconnected)
        return;
    if (start < 0)
        start = 0;
    NetPacket packet;
    packet.writeU16(kNetGameData);
    packet.writeU8(static_cast<unsigned>(recvStart_) & 0xff);
    packet.writeU8(static_cast<unsigned>(start) & 0xff);
    packet.writeU8(static_cast<unsigned>(end - start + 1));
    for (int i = start; i <= end; ++i) {
        const Sent& sent = sendQueue_[static_cast<std::size_t>(i % kNetBackupTics)];
        packet.writeU16(static_cast<unsigned>(lastLatency_));
        NetWriteTicDiff(packet, sent.cmd, settings_.lowresTurn != 0);
    }
    send(packet, nowMs);
    // (The packet acknowledged what came.)
    needAck_ = false;
}

void NetClient::sendTiccmd(const NetTiccmd& cmd, int maketic, std::uint32_t nowMs)
{
    Sent& sent = sendQueue_[static_cast<std::size_t>(maketic % kNetBackupTics)];
    sent.active = true;
    sent.seq = static_cast<unsigned>(maketic);
    sent.time = nowMs;
    sent.cmd = NetMakeTicDiff(lastTiccmd_, cmd);
    lastTiccmd_ = cmd;
    sendTics(maketic - settings_.extratics, maketic, nowMs);
}

// The clock, nudged by how this player's round trip compares with the
// slowest other's (Chocolate Doom's PID filter, its constants).
void NetClient::updateClockSync(unsigned seq, int remoteLatency, std::uint32_t nowMs)
{
    const Sent& sent = sendQueue_[seq % kNetBackupTics];
    // (Only a command this player sent: a slot never used has no time to
    // measure from. Chocolate Doom's clock starts at 0, so there the slip
    // is only the seconds since it started; ours is the system's uptime,
    // which would throw the clock out for good.)
    if (!sent.active)
        return;
    int latency;
    if (seq == sent.seq)
        latency = since(nowMs, sent.time);
    else if (seq > sent.seq)
        latency = 0; // everyone's came before ours went
    else
        return;
    constexpr double kP = 0.1;
    constexpr double kI = 0.01;
    constexpr double kD = 0.02;
    constexpr double kFracUnit = 65536.0;
    const int error = latency - remoteLatency;
    cumulError_ += error;
    offsetMs_ = static_cast<int>(kP * (kFracUnit * error) - kI * (kFracUnit * cumulError_) +
                                 (kD * kFracUnit) * (lastError_ - error));
    lastError_ = error;
    lastLatency_ = latency;
    if (latencyCount_ == 0)
        latencySince_ = nowMs;
    latencySum_ += latency;
    ++latencyCount_;
    if (since(nowMs, latencySince_) >= 1000) {
        averageLatency_ = latencySum_ / latencyCount_;
        latencySum_ = 0;
        latencyCount_ = 0;
    }
}

void NetClient::sendResendRequest(int start, int end, std::uint32_t nowMs)
{
    NetPacket packet;
    packet.writeU16(kNetGameDataResend);
    packet.writeU32(static_cast<unsigned>(start));
    packet.writeU8(static_cast<unsigned>(end - start + 1));
    send(packet, nowMs);
    for (int i = start; i <= end; ++i) {
        const int index = i - recvStart_;
        if (index >= 0 && index < kNetBackupTics)
            recvWindow_[static_cast<std::size_t>(index)].resendTime = nowMs;
    }
}

void NetClient::checkResends(std::uint32_t nowMs)
{
    const bool maybeDeadlocked = since(nowMs, gamedataRecvTime_) > static_cast<int>(kDeadlockMs);
    int resendStart = -1;
    int resendEnd = -1;
    for (int i = 0; i < kNetBackupTics; ++i) {
        const Received& received = recvWindow_[static_cast<std::size_t>(i)];
        bool needResend = !received.active && received.resendTime != 0 &&
                          since(nowMs, received.resendTime) > static_cast<int>(kResendAfterMs);
        // Nothing for a long while: the tics may all have been lost (and
        // with them anything that would make us ask): ask for the first.
        if (i == 0 && !received.active && received.resendTime == 0 && maybeDeadlocked)
            needResend = true;
        if (needResend) {
            if (resendStart < 0)
                resendStart = i;
            resendEnd = i;
        } else if (resendStart >= 0) {
            sendResendRequest(recvStart_ + resendStart, recvStart_ + resendEnd, nowMs);
            resendStart = -1;
        }
    }
    if (resendStart >= 0)
        sendResendRequest(recvStart_ + resendStart, recvStart_ + resendEnd, nowMs);
    if (needAck_ && since(nowMs, gamedataRecvTime_) > static_cast<int>(kAckAfterMs))
        sendGameDataAck(nowMs);
}

void NetClient::parseGameData(NetPacket& packet, std::uint32_t nowMs)
{
    unsigned low = 0;
    unsigned numTics = 0;
    if (!packet.readU8(low) || !packet.readU8(numTics))
        return;
    if (!needAck_) {
        needAck_ = true;
        gamedataRecvTime_ = nowMs;
    }
    const int seq = static_cast<int>(NetExpandTicNum(static_cast<unsigned>(recvStart_), low));
    for (unsigned i = 0; i < numTics; ++i) {
        NetFullTiccmd cmd;
        if (!NetReadFullTiccmd(packet, cmd, settings_.lowresTurn != 0))
            return;
        const int index = seq - recvStart_ + static_cast<int>(i);
        if (index < 0 || index >= kNetBackupTics)
            continue;
        Received& received = recvWindow_[static_cast<std::size_t>(index)];
        received.active = true;
        received.cmd = cmd;
        // (Only the packet's last tic times the round trip: an earlier one
        // may be one sent again.)
        if (i == numTics - 1)
            updateClockSync(static_cast<unsigned>(seq) + i, cmd.latency, nowMs);
    }
    // Tics missing before this packet's: ask for them.
    int resendEnd = seq - recvStart_;
    if (resendEnd <= 0)
        return;
    if (resendEnd >= kNetBackupTics)
        resendEnd = kNetBackupTics - 1;
    int index = resendEnd - 1;
    int resendStart = resendEnd;
    while (index >= 0) {
        const Received& received = recvWindow_[static_cast<std::size_t>(index)];
        if (received.active || received.resendTime != 0)
            break;
        resendStart = index;
        --index;
    }
    if (resendStart < resendEnd)
        sendResendRequest(recvStart_ + resendStart, recvStart_ + resendEnd - 1, nowMs);
}

void NetClient::parseResendRequest(NetPacket& packet, std::uint32_t nowMs)
{
    unsigned startU = 0;
    unsigned numTics = 0;
    if (!packet.readU32(startU) || !packet.readU8(numTics))
        return;
    long long start = startU;
    long long end = start + static_cast<long long>(numTics) - 1;
    const auto have = [this](long long tic) {
        const Sent& sent = sendQueue_[static_cast<std::size_t>(tic % kNetBackupTics)];
        return sent.active && sent.seq == static_cast<unsigned>(tic);
    };
    // Only what is still here.
    while (start <= end && !have(start))
        ++start;
    while (start <= end && !have(end))
        --end;
    if (start <= end)
        sendTics(static_cast<int>(start), static_cast<int>(end), nowMs);
}

void NetClient::advanceWindow()
{
    while (recvWindow_[0].active) {
        TicSet set;
        const NetFullTiccmd& cmd = recvWindow_[0].cmd;
        for (std::size_t i = 0; i < kNetMaxPlayers; ++i) {
            if (static_cast<int>(i) == settings_.consolePlayer)
                continue;
            set.ingame[i] = cmd.playeringame[i];
            if (cmd.playeringame[i]) {
                set.cmds[i] = NetApplyTicDiff(recvBase_[i], cmd.cmds[i]);
                recvBase_[i] = set.cmds[i];
            }
        }
        ready_.push_back(set);
        for (std::size_t i = 0; i + 1 < recvWindow_.size(); ++i)
            recvWindow_[i] = recvWindow_[i + 1];
        recvWindow_.back() = Received();
        ++recvStart_;
    }
}

bool NetClient::takeTic(std::array<NetTiccmd, kNetMaxPlayers>& cmds,
                        std::array<bool, kNetMaxPlayers>& ingame)
{
    if (ready_.empty())
        return false;
    cmds = ready_.front().cmds;
    ingame = ready_.front().ingame;
    ready_.pop_front();
    return true;
}

} // namespace engine
