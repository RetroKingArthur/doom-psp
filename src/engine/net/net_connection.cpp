// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_common.c)
#include "net/net_connection.h"

namespace engine {

namespace {

constexpr int kMaxRetries = 5;
constexpr std::uint32_t kResendMs = 1000;
constexpr std::uint32_t kSleepMs = 5000;

// (Times wrap: compare by difference.)
bool olderThan(std::uint32_t nowMs, std::uint32_t thenMs, std::uint32_t ms)
{
    return static_cast<std::int32_t>(nowMs - thenMs) > static_cast<std::int32_t>(ms);
}

} // namespace

void NetConnection::init(NetTransport* transport, const platform::NetAddress& address,
                         NetProtocol protocol, std::uint32_t nowMs)
{
    transport_ = transport;
    address_ = address;
    protocol_ = protocol;
    sentOnce_ = false;
    retries_ = 0;
    reliable_.clear();
    reliableSendSeq_ = 0;
    reliableRecvSeq_ = 0;
    keepaliveRecv_ = nowMs;
    keepaliveSend_ = nowMs;
}

void NetConnection::initClient(NetTransport* transport, const platform::NetAddress& address,
                               NetProtocol protocol, std::uint32_t nowMs)
{
    init(transport, address, protocol, nowMs);
    state_ = State::Connecting;
}

void NetConnection::initServer(NetTransport* transport, const platform::NetAddress& address,
                               NetProtocol protocol, std::uint32_t nowMs)
{
    init(transport, address, protocol, nowMs);
    state_ = State::Connected;
}

void NetConnection::send(const NetPacket& packet, std::uint32_t nowMs)
{
    keepaliveSend_ = nowMs;
    transport_->send(address_, packet.data(), packet.size());
}

void NetConnection::sendType(unsigned type, std::uint32_t nowMs)
{
    NetPacket packet;
    packet.writeU16(type);
    send(packet, nowMs);
}

NetPacket& NetConnection::newReliable(unsigned type)
{
    Reliable& entry = reliable_.emplace_back();
    entry.packet.writeU16(type | kNetReliable);
    entry.packet.writeU8(reliableSendSeq_ & 0xff);
    entry.seq = reliableSendSeq_;
    reliableSendSeq_ = (reliableSendSeq_ + 1) & 0xff;
    return entry.packet;
}

bool NetConnection::handle(NetPacket& packet, unsigned& type, std::uint32_t nowMs)
{
    keepaliveRecv_ = nowMs;
    if (type & kNetReliable) {
        unsigned seq = 0;
        if (!packet.readU8(seq))
            return true;
        const bool inOrder = seq == (reliableRecvSeq_ & 0xff);
        if (inOrder)
            reliableRecvSeq_ = (reliableRecvSeq_ + 1) & 0xff;
        // Acknowledged either way (where the other end should be).
        NetPacket ack;
        ack.writeU16(kNetReliableAck);
        ack.writeU8(reliableRecvSeq_ & 0xff);
        send(ack, nowMs);
        if (!inOrder)
            return true;
        type &= ~kNetReliable;
    }
    switch (type) {
    case kNetDisconnect:
        // The other end leaves: acknowledged, then a while to say so again.
        sendType(kNetDisconnectAck, nowMs);
        lastSend_ = nowMs;
        sentOnce_ = true;
        state_ = State::DisconnectedSleep;
        reason_ = Reason::Remote;
        return true;
    case kNetDisconnectAck:
        if (state_ == State::Disconnecting) {
            state_ = State::Disconnected;
            reason_ = Reason::Local;
            sentOnce_ = false;
        }
        return true;
    case kNetKeepalive:
        return true;
    case kNetReliableAck: {
        unsigned seq = 0;
        if (packet.readU8(seq) && !reliable_.empty() && seq == ((reliable_.front().seq + 1) & 0xff))
            reliable_.pop_front();
        return true;
    }
    default:
        return false;
    }
}

void NetConnection::disconnect()
{
    if (state_ != State::Disconnected && state_ != State::Disconnecting &&
        state_ != State::DisconnectedSleep) {
        state_ = State::Disconnecting;
        reason_ = Reason::Local;
        sentOnce_ = false;
        retries_ = 0;
    }
}

void NetConnection::run(std::uint32_t nowMs)
{
    switch (state_) {
    case State::Connected:
        if (olderThan(nowMs, keepaliveRecv_, timeoutMs_)) {
            state_ = State::Disconnected;
            reason_ = Reason::Timeout;
        }
        if (olderThan(nowMs, keepaliveSend_, kKeepaliveMs))
            sendType(kNetKeepalive, nowMs);
        // (One reliable packet at a time, again every second.)
        if (!reliable_.empty()) {
            Reliable& first = reliable_.front();
            if (!first.sent || olderThan(nowMs, first.lastSend, kResendMs)) {
                send(first.packet, nowMs);
                first.sent = true;
                first.lastSend = nowMs;
            }
        }
        break;
    case State::Disconnecting:
        if (!sentOnce_ || olderThan(nowMs, lastSend_, kResendMs)) {
            if (retries_ < kMaxRetries) {
                sendType(kNetDisconnect, nowMs);
                lastSend_ = nowMs;
                sentOnce_ = true;
                ++retries_;
            } else {
                state_ = State::Disconnected;
                reason_ = Reason::Local;
            }
        }
        break;
    case State::DisconnectedSleep:
        if (olderThan(nowMs, lastSend_, kSleepMs)) {
            state_ = State::Disconnected;
            reason_ = Reason::Remote;
        }
        break;
    default:
        break;
    }
}

} // namespace engine
