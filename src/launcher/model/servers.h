// SPDX-License-Identifier: GPL-2.0-or-later
//
// The saved servers (ONLINE's LIST, OPTIONS: MULTIPLAYER: SERVERS), the last
// used first, kept in servers.txt: a line each, NAME<tab>ADDRESS (or just an
// address, which names it).
//
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace engine::launcher {

// A saved server: what you call it, where it is.
struct Server
{
    std::string name;
    std::string address; // host[:port]
};

constexpr std::size_t kMaxServers = 32;
constexpr std::size_t kMaxServerName = 24;

class ServerList : public std::vector<Server>
{
public:
    // The list as servers.txt has it.
    static ServerList read();
    void load() { *this = read(); }
    void save() const;
    // A server first (new, or moved up: the last used first), saved.
    void putFirst(Server server);
};

} // namespace engine::launcher
