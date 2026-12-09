// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_common.c)
//
// One end of a connection between a player and the server, as Chocolate
// Doom keeps it: keep-alives (something is sent at least every second;
// silence for 30 seconds ends it), reliable packets (sent again every
// second until acknowledged, delivered in order), and the disconnect
// handshake.
#pragma once

#include "net/net_structs.h"
#include "net/net_transport.h"

#include <cstdint>
#include <list>

namespace engine {

class NetConnection
{
public:
    enum class State
    {
        Connecting, // a player: SYN sent, waiting for the answer
        Connected,
        Disconnecting, // DISCONNECT sent, waiting for its acknowledgement
        Disconnected,
        DisconnectedSleep, // the other end left: still answering for 5 s
    };
    enum class Reason
    {
        Local,   // this end asked
        Remote,  // the other end asked
        Timeout, // silence
    };

    static constexpr std::uint32_t kTimeoutMs = 30000;
    // Silence that ends the connection (kTimeoutMs unless set).
    void setTimeout(std::uint32_t ms) { timeoutMs_ = ms; }
    static constexpr std::uint32_t kKeepaliveMs = 1000;

    void initClient(NetTransport* transport, const platform::NetAddress& address,
                    NetProtocol protocol, std::uint32_t nowMs);
    void initServer(NetTransport* transport, const platform::NetAddress& address,
                    NetProtocol protocol, std::uint32_t nowMs);

    // Sends a packet now (everything goes through here: it counts for the
    // keep-alive).
    void send(const NetPacket& packet, std::uint32_t nowMs);
    // A new reliable packet of `type`, header written: the caller adds its
    // body; it is sent by run().
    NetPacket& newReliable(unsigned type);
    // A packet received from the other end, its type read: false if it is
    // not one of the connection's own (the caller's to handle; `type`
    // without the reliable bit). True: handled here, or a reliable packet
    // out of order (dropped).
    bool handle(NetPacket& packet, unsigned& type, std::uint32_t nowMs);
    void disconnect();
    // Sends what is due: keep-alives, reliable packets, disconnects.
    void run(std::uint32_t nowMs);

    State state() const { return state_; }
    void setState(State state) { state_ = state; }
    Reason reason() const { return reason_; }
    void setReason(Reason reason) { reason_ = reason; }
    NetProtocol protocol() const { return protocol_; }
    void setProtocol(NetProtocol protocol) { protocol_ = protocol; }
    const platform::NetAddress& address() const { return address_; }
    NetTransport* transport() const { return transport_; }
    // When the last packet came from the other end.
    std::uint32_t lastHeard() const { return keepaliveRecv_; }

private:
    struct Reliable
    {
        NetPacket packet;
        bool sent = false;
        std::uint32_t lastSend = 0;
        unsigned seq = 0;
    };

    void init(NetTransport* transport, const platform::NetAddress& address, NetProtocol protocol,
              std::uint32_t nowMs);
    void sendType(unsigned type, std::uint32_t nowMs);

    NetTransport* transport_ = nullptr;
    platform::NetAddress address_;
    State state_ = State::Disconnected;
    Reason reason_ = Reason::Local;
    NetProtocol protocol_ = NetProtocol::Unknown;
    bool sentOnce_ = false; // (last_send_time >= 0)
    std::uint32_t lastSend_ = 0;
    int retries_ = 0;
    std::uint32_t keepaliveSend_ = 0;
    std::uint32_t keepaliveRecv_ = 0;
    std::list<Reliable> reliable_;
    unsigned reliableSendSeq_ = 0;
    unsigned reliableRecvSeq_ = 0;
    std::uint32_t timeoutMs_ = kTimeoutMs;
};

} // namespace engine
