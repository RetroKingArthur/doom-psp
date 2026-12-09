// SPDX-License-Identifier: GPL-2.0-or-later
//
// Datagrams to and from other machines, by address: a UDP or local
// wireless socket in the game, memory in the tests. The network code
// knows nothing more of the platform.
#pragma once

#include "platform/Platform.h"

#include <cstddef>
#include <memory>

namespace engine {

class NetTransport
{
public:
    virtual ~NetTransport() = default;
    virtual void send(const platform::NetAddress& to, const void* data, std::size_t size) = 0;
    // Non-blocking. Returns the number of bytes received, or -1 if none.
    virtual int receive(void* data, std::size_t capacity, platform::NetAddress& from) = 0;
};

// Two transports joined to each other in memory (Chocolate Doom's
// net_loop): a hosting machine's own player and its server. Each side
// sees the other at kLoopbackAddress.
class NetLoopback
{
public:
    NetLoopback();
    ~NetLoopback();
    NetTransport& client();
    NetTransport& server();

    // The other side's address, as each side sees it.
    static platform::NetAddress address();

private:
    class End;
    std::unique_ptr<End> client_;
    std::unique_ptr<End> server_;
};

} // namespace engine
