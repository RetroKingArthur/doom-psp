// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaNetwork.h"

#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>

#include <cstdio>
#include <cstring>

namespace vita {

namespace {

// The library's own memory (its sockets' buffers, the resolver's).
constexpr int kNetMemory = 1024 * 1024;
alignas(64) unsigned char g_netMemory[kNetMemory];

// How long a search or a game waits for the system's Wi-Fi connection.
constexpr int kConnectTimeoutMs = 15000;
// (sceNetInit or sceNetCtlInit called again: already up, and fine.)
constexpr int kAlreadyInitialized = static_cast<int>(0x80410110u);
constexpr int kCtlAlreadyInitialized = static_cast<int>(0x80412102u);

void log(const char* message)
{
    platform::system().log(message);
}

// Logs a failed step with its SCE error code; returns whether it succeeded.
bool check(const char* step, int result)
{
    if (result >= 0)
        return true;
    char line[96];
    std::snprintf(line, sizeof(line), "VitaNetwork: %s failed (0x%08x)\n", step,
                  static_cast<unsigned>(result));
    log(line);
    return false;
}

SceNetSockaddrIn socketAddress(const platform::NetAddress& to)
{
    SceNetSockaddrIn addr{};
    addr.sin_len = sizeof(addr);
    addr.sin_family = SCE_NET_AF_INET;
    addr.sin_port = sceNetHtons(to.port);
    std::memcpy(&addr.sin_addr, to.bytes, 4);
    return addr;
}

class UdpSocket final : public platform::DatagramSocket
{
public:
    explicit UdpSocket(int socket) : socket_(socket) {}
    ~UdpSocket() override { sceNetSocketClose(socket_); }
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    void send(const platform::NetAddress& to, const void* data, std::size_t size) override
    {
        const SceNetSockaddrIn addr = socketAddress(to);
        sceNetSendto(socket_, data, static_cast<unsigned>(size), 0,
                     reinterpret_cast<const SceNetSockaddr*>(&addr), sizeof(addr));
    }

    int receive(void* data, std::size_t capacity, platform::NetAddress& from) override
    {
        SceNetSockaddrIn addr{};
        unsigned int length = sizeof(addr);
        const int got =
            sceNetRecvfrom(socket_, data, static_cast<unsigned>(capacity), SCE_NET_MSG_DONTWAIT,
                           reinterpret_cast<SceNetSockaddr*>(&addr), &length);
        if (got <= 0)
            return -1;
        from = platform::NetAddress();
        std::memcpy(from.bytes, &addr.sin_addr, 4);
        from.port = sceNetNtohs(addr.sin_port);
        return got;
    }

private:
    int socket_;
};

} // namespace

VitaNetwork::~VitaNetwork()
{
    closeStack();
}

bool VitaNetwork::start()
{
    if (!moduleLoaded_) {
        if (sceSysmoduleIsLoaded(SCE_SYSMODULE_NET) != SCE_SYSMODULE_LOADED &&
            !check("load the net module", sceSysmoduleLoadModule(SCE_SYSMODULE_NET)))
            return false;
        moduleLoaded_ = true;
    }
    if (!netInit_) {
        SceNetInitParam param{};
        param.memory = g_netMemory;
        param.size = kNetMemory;
        param.flags = 0;
        const int result = sceNetInit(&param);
        if (result != kAlreadyInitialized && !check("sceNetInit", result))
            return false;
        netInit_ = true;
    }
    if (!ctlInit_) {
        const int result = sceNetCtlInit();
        if (result != kCtlAlreadyInitialized && !check("sceNetCtlInit", result))
            return false;
        ctlInit_ = true;
    }
    return true;
}

bool VitaNetwork::connected()
{
    int state = SCE_NETCTL_STATE_DISCONNECTED;
    return sceNetCtlInetGetState(&state) >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
}

// --- Local wireless ----------------------------------------------------------

std::unique_ptr<platform::DatagramSocket> VitaNetwork::openLocal(std::uint16_t,
                                                                 const Progress&)
{
    log("VitaNetwork: no ad hoc here yet\n");
    return nullptr;
}

// --- Wi-Fi --------------------------------------------------------------------

bool VitaNetwork::connectInternet(const Progress& progress, int)
{
    if (!start())
        return false;
    // The system connects by itself (Wi-Fi on, a network saved): waited for.
    for (int waited = 0; !connected(); waited += 100) {
        if (waited >= kConnectTimeoutMs || !progress()) {
            log("VitaNetwork: Wi-Fi not connected (is Wi-Fi on, with a network saved?)\n");
            return false;
        }
        sceKernelDelayThread(100 * 1000);
    }
    SceNetCtlInfo info{};
    if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0) {
        char line[64];
        std::snprintf(line, sizeof(line), "VitaNetwork: Wi-Fi connected, %s\n", info.ip_address);
        log(line);
    }
    return true;
}

platform::Network::Connecting VitaNetwork::connecting()
{
    return netInit_ && ctlInit_ && connected() ? Connecting::Up : Connecting::No;
}

std::string VitaNetwork::connectionName()
{
    SceNetCtlInfo info{};
    if (!ctlInit_ || !connected() || sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_SSID, &info) < 0)
        return {};
    info.ssid[sizeof(info.ssid) - 1] = 0;
    return info.ssid;
}

std::unique_ptr<platform::DatagramSocket> VitaNetwork::openUdp(std::uint16_t port)
{
    if (!netInit_)
        return nullptr;
    const int s = sceNetSocket("doom udp", SCE_NET_AF_INET, SCE_NET_SOCK_DGRAM, 0);
    if (!check("socket", s))
        return nullptr;
    const int on = 1;
    sceNetSetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &on, sizeof(on));
    sceNetSetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_BROADCAST, &on, sizeof(on)); // (finding a game nearby)
    SceNetSockaddrIn addr{};
    addr.sin_len = sizeof(addr);
    addr.sin_family = SCE_NET_AF_INET;
    addr.sin_port = sceNetHtons(port);
    addr.sin_addr.s_addr = SCE_NET_INADDR_ANY;
    if (!check("bind",
               sceNetBind(s, reinterpret_cast<const SceNetSockaddr*>(&addr), sizeof(addr)))) {
        sceNetSocketClose(s);
        return nullptr;
    }
    return std::make_unique<UdpSocket>(s);
}

bool VitaNetwork::resolve(const std::string& host, platform::NetAddress& address)
{
    if (!start())
        return false;
    SceNetInAddr addr{};
    if (sceNetInetPton(SCE_NET_AF_INET, host.c_str(), &addr) != 1) {
        // A name: the resolver (DNS), a few seconds at the most.
        const int resolver = sceNetResolverCreate("doom resolver", nullptr, 0);
        if (!check("sceNetResolverCreate", resolver))
            return false;
        const int found =
            sceNetResolverStartNtoa(resolver, host.c_str(), &addr, 2 * 1000 * 1000, 3, 0);
        sceNetResolverDestroy(resolver);
        if (!check("resolve", found))
            return false;
    }
    std::memcpy(address.bytes, &addr, 4);
    return true;
}

bool VitaNetwork::localAddress(platform::NetAddress& address)
{
    SceNetCtlInfo info{};
    if (!ctlInit_ || sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) < 0)
        return false;
    SceNetInAddr addr{};
    if (sceNetInetPton(SCE_NET_AF_INET, info.ip_address, &addr) != 1)
        return false;
    std::memcpy(address.bytes, &addr, 4);
    return true;
}

platform::NetAddress VitaNetwork::broadcast(bool local, std::uint16_t port)
{
    platform::NetAddress address;
    std::memset(address.bytes, 0xff, local ? 6 : 4);
    address.port = port;
    return address;
}

void VitaNetwork::closeStack()
{
    // (The system's Wi-Fi stays connected: only our use of the library
    // ends, as a game's network ends.)
    if (ctlInit_) {
        sceNetCtlTerm();
        ctlInit_ = false;
    }
    if (netInit_) {
        sceNetTerm();
        netInit_ = false;
    }
}

} // namespace vita
