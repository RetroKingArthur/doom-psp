// SPDX-License-Identifier: GPL-2.0-or-later
//
// Network play on the PSP.
//
// Local wireless: every console joins one ad-hoc group (sceNetAdhocctl,
// "DOOMPSP") and exchanges datagrams with the others over a PDP socket
// (sceNetAdhocPdp*), addressed by hardware address; the broadcast address
// reaches every console in the group (finding a game). Who hosts and who
// plays is the engine's business (net/).
//
// Wi-Fi: the system's connection dialog brings it up (the player picks a
// saved connection); UDP sockets (sceNetInet) then reach the LAN and the
// internet, the network's broadcast address every console on the LAN.
//
#pragma once

#include "../Platform.h"

namespace psp {

class PspNetwork final : public platform::Network
{
public:
    ~PspNetwork() override;

    std::unique_ptr<platform::DatagramSocket> openLocal(std::uint16_t port,
                                                        const Progress& progress) override;

    bool connectInternet(const Progress& progress, int connection) override;
    std::unique_ptr<platform::DatagramSocket> openUdp(std::uint16_t port) override;
    std::unique_ptr<platform::StreamListener> listen(std::uint16_t port) override;
    std::unique_ptr<platform::StreamSocket> connect(const std::string& host, std::uint16_t port,
                                                    bool secure) override;
    bool resolve(const std::string& host, platform::NetAddress& address) override;
    bool localAddress(platform::NetAddress& address) override;

    platform::NetAddress broadcast(bool local, std::uint16_t port) override;
    std::string connectionName() override;
    int connectionNumber(const std::string& name) override;
    std::vector<std::string> connectionNames() override;
    bool beginInternet(int connection) override;
    Connecting connecting() override;

    // Takes the network down (local wireless and Wi-Fi are not up together).
    void disconnect() override { closeStack(); }
    void closeStack();

private:
    bool startLocal();
    bool startInternet();

    bool commonLoaded_ = false;
    bool adhocLoaded_ = false;
    bool inetLoaded_ = false;
    bool netInit_ = false;
    bool adhocInit_ = false;
    bool ctlInit_ = false;
    bool adhocConnected_ = false;
    bool channelSet_ = false;   // (ad hoc's channel 1 for AUTOMATIC: put back)
    bool powerSaveSet_ = false; // (WLAN power save off for ad hoc: put back)
    bool inetInit_ = false;
    bool apctlInit_ = false;
    bool apctlConnected_ = false;
    // A connection begun in the background (beginInternet), since when.
    bool pending_ = false;
    unsigned pendingSince_ = 0;
};

} // namespace psp
