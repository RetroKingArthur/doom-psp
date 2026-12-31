// SPDX-License-Identifier: GPL-2.0-or-later
//
// Network play on the PS Vita.
//
// Wi-Fi: the system keeps the Vita connected (Settings: Network); a search
// or a game waits for that connection (sceNetCtl), the system's network
// dialog brought up if it does not come by itself, then UDP sockets
// (sceNet) reach the LAN and the internet, the network's broadcast address
// every console on the LAN (PSPs included: the same protocol).
//
// Local wireless (ad hoc): the PSP's way, by the Vita's PSP-compatible
// library (ScePspnetAdhoc): its id (DOOMPSP00) given, the system's
// network check dialog (PSP AD HOC) joins the group every console of this
// game meets in (DOOMPSP), or makes it; PDP sockets then exchange
// datagrams by hardware address, as on the PSP.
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
    void closeLocal();
    // HTTP and SSL, for the system's network dialog (PSN mode).
    void startHttp();

    bool moduleLoaded_ = false;
    bool netInit_ = false;
    bool ctlInit_ = false;
    bool httpInit_ = false;
    bool sslInit_ = false;
    // Ad hoc's: the PSP-compatible library loaded, set up, the group
    // joined (the dialog's).
    bool adhocModule_ = false;
    bool adhocInit_ = false;
    bool adhocctlInit_ = false;
    bool adhocJoined_ = false;
    int adhocCallback_ = -1; // (the system's ad-hoc events, logged)
};

} // namespace vita
