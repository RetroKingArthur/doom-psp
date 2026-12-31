// SPDX-License-Identifier: GPL-2.0-or-later
//
// Network play on the PS Vita.
//
// Wi-Fi: the system keeps the Vita connected (Settings: Network); a search
// or a game waits for that connection (sceNetCtl), then UDP sockets
// (sceNet) reach the LAN and the internet, the network's broadcast address
// every console on the LAN (PSPs included: the same protocol).
//
// Local wireless (ad hoc): not yet. The system's PSP-compatible ad-hoc
// library has the sockets, but nothing to join a group with.
//
#pragma once

#include "../Platform.h"

namespace vita {

class VitaNetwork final : public platform::Network
{
public:
    ~VitaNetwork() override;

    std::unique_ptr<platform::DatagramSocket> openLocal(std::uint16_t port,
                                                        const Progress& progress) override;

    bool connectInternet(const Progress& progress, int connection) override;
    std::unique_ptr<platform::DatagramSocket> openUdp(std::uint16_t port) override;
    bool resolve(const std::string& host, platform::NetAddress& address) override;
    bool localAddress(platform::NetAddress& address) override;

    platform::NetAddress broadcast(bool local, std::uint16_t port) override;
    std::string connectionName() override;
    Connecting connecting() override;

    // (The system's connection stays: only the library is let go.)
    void disconnect() override { closeStack(); }
    void closeStack();

private:
    bool start();
    static bool connected();

    bool moduleLoaded_ = false;
    bool netInit_ = false;
    bool ctlInit_ = false;
};

} // namespace vita
