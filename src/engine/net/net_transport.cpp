// SPDX-License-Identifier: GPL-2.0-or-later
#include "net/net_transport.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

namespace engine {

class NetLoopback::End : public NetTransport
{
public:
    End* other = nullptr;
    std::deque<std::vector<std::uint8_t>> inbox;

    void send(const platform::NetAddress&, const void* data, std::size_t size) override
    {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        other->inbox.emplace_back(bytes, bytes + size);
    }

    int receive(void* data, std::size_t capacity, platform::NetAddress& from) override
    {
        if (inbox.empty())
            return -1;
        const std::vector<std::uint8_t> packet = std::move(inbox.front());
        inbox.pop_front();
        const std::size_t size = std::min(capacity, packet.size());
        std::memcpy(data, packet.data(), size);
        from = address();
        return static_cast<int>(size);
    }
};

NetLoopback::NetLoopback() : client_(std::make_unique<End>()), server_(std::make_unique<End>())
{
    client_->other = server_.get();
    server_->other = client_.get();
}

NetLoopback::~NetLoopback() = default;

NetTransport& NetLoopback::client()
{
    return *client_;
}

NetTransport& NetLoopback::server()
{
    return *server_;
}

platform::NetAddress NetLoopback::address()
{
    // (No real machine's: port 0.)
    platform::NetAddress address;
    address.bytes[0] = 127;
    address.bytes[3] = 1;
    address.port = 0;
    return address;
}

} // namespace engine
