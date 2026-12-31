// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaNetwork.h"

#include "VitaSystem.h"

#include <psp2/common_dialog.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/libssl.h>
#include <psp2/net/http.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/netcheck_dialog.h>
#include <psp2/pspnet_adhoc.h>
#include <psp2/pspnet_adhocctl.h>
#include <psp2/sysmodule.h>

#include <cstdio>
#include <cstring>

namespace vita {

namespace {

// The library's own memory (its sockets' buffers, the resolver's).
constexpr int kNetMemory = 1024 * 1024;
alignas(64) unsigned char g_netMemory[kNetMemory];

// How long a search or a game waits for the system's Wi-Fi connection: on
// its own first, then after the system's network dialog.
constexpr int kOnItsOwnMs = 3000;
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

// Ad hoc: the PSP's id and group (consoles meet only others with the same
// id, in the same group).
constexpr char kProductId[] = "DOOMPSP00";
constexpr char kGroup[] = "DOOMPSP";
constexpr unsigned kPdpBuffer = 0x4000;
constexpr int kAdhocWaitMs = 10000;
void adhocEvent(int event, void*)
{
    int error = 0;
    sceNetCtlAdhocGetResult(event, &error);
    char line[96];
    std::snprintf(line, sizeof(line), "VitaNetwork: ad hoc event %d (result 0x%08x)\n", event,
                  static_cast<unsigned>(error));
    log(line);
}

// A PDP socket (the PSP's datagrams, by hardware address).
class LocalSocket final : public platform::DatagramSocket
{
public:
    explicit LocalSocket(int socket) : socket_(socket) {}
    ~LocalSocket() override { sceNetAdhocPdpDelete(socket_, 0); }
    LocalSocket(const LocalSocket&) = delete;
    LocalSocket& operator=(const LocalSocket&) = delete;

    void send(const platform::NetAddress& to, const void* data, std::size_t size) override
    {
        // Not waiting first; the radio still busy (WOULD_BLOCK: the packet
        // would be lost), sent again waiting kSendWaitUs at most.
        SceNetEtherAddr mac{};
        std::memcpy(mac.data, to.bytes, 6);
        const int length = static_cast<int>(size);
        int sent = sceNetAdhocPdpSend(socket_, &mac, to.port, data, length, 0, 1);
        if (sent == kWouldBlock) {
            const SceUInt64 start = sceKernelGetProcessTimeWide();
            sent = sceNetAdhocPdpSend(socket_, &mac, to.port, data, length, kSendWaitUs, 0);
            ++waited_;
            waitedUs_ += sceKernelGetProcessTimeWide() - start;
        }
        if (++sends_ % kReportEvery == 0) {
            char line[128];
            std::snprintf(line, sizeof(line),
                          "VitaNetwork: ad hoc sends: %u, %u waited for (%u us each), %u failed\n",
                          kReportEvery, waited_,
                          waited_ ? static_cast<unsigned>(waitedUs_ / waited_) : 0u, failures_);
            log(line);
            waited_ = 0;
            waitedUs_ = 0;
        }
        if (sent < 0 && failures_++ % 100 == 0) {
            char line[96];
            std::snprintf(line, sizeof(line),
                          "VitaNetwork: ad hoc send failed (0x%08x), %u so far\n",
                          static_cast<unsigned>(sent), failures_);
            log(line);
        }
    }

    int receive(void* data, std::size_t capacity, platform::NetAddress& from) override
    {
        SceNetEtherAddr mac{};
        SceUShort16 port = 0;
        int length = static_cast<int>(capacity);
        if (sceNetAdhocPdpRecv(socket_, &mac, &port, data, &length, 0, 1) < 0 || length <= 0)
            return -1;
        from = platform::NetAddress();
        std::memcpy(from.bytes, mac.data, 6);
        from.port = port;
        return length;
    }

private:
    static constexpr int kWouldBlock = static_cast<int>(0x80410709u);
    static constexpr unsigned kSendWaitUs = 5000;
    static constexpr unsigned kReportEvery = 500;
    int socket_;
    unsigned failures_ = 0;
    unsigned sends_ = 0, waited_ = 0;
    SceUInt64 waitedUs_ = 0;
};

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

void VitaNetwork::startHttp()
{
    if (httpInit_)
        return;
    if (check("load the HTTP module", sceSysmoduleLoadModule(SCE_SYSMODULE_HTTP)) &&
        check("load the SSL module", sceSysmoduleLoadModule(SCE_SYSMODULE_SSL))) {
        sslInit_ = check("sceSslInit", sceSslInit(SCE_NETCHECK_DIALOG_LEAST_SSL_POOL_SIZE));
        httpInit_ = check("sceHttpInit", sceHttpInit(SCE_NETCHECK_DIALOG_LEAST_HTTP_POOL_SIZE));
    }
}

bool VitaNetwork::connected()
{
    int state = SCE_NETCTL_STATE_DISCONNECTED;
    return sceNetCtlInetGetState(&state) >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
}

// --- Local wireless ----------------------------------------------------------

std::unique_ptr<platform::DatagramSocket> VitaNetwork::openLocal(std::uint16_t port,
                                                                 const Progress&)
{
    // (Logged as it goes, and written out at the end: a search that finds
    // nothing starts no game, which would write it.)
    struct Flush
    {
        ~Flush() { platform::system().flushLog(); }
    } flush;
    log("VitaNetwork: ad hoc: the PSP's library, the system's dialog joins DOOMPSP\n");
    closeStack(); // (from nothing: Wi-Fi's use of the library let go)
    if (!start())
        return nullptr;
    if (adhocCallback_ < 0)
        sceNetCtlAdhocRegisterCallback(adhocEvent, nullptr, &adhocCallback_);
    if (!adhocModule_) {
        if (sceSysmoduleIsLoaded(SCE_SYSMODULE_PSPNET_ADHOC) != SCE_SYSMODULE_LOADED &&
            !check("load the PSP ad-hoc module",
                   sceSysmoduleLoadModule(SCE_SYSMODULE_PSPNET_ADHOC)))
            return nullptr;
        adhocModule_ = true;
    }
    if (!check("sceNetAdhocInit", sceNetAdhocInit())) {
        closeLocal();
        return nullptr;
    }
    adhocInit_ = true;
    SceNetAdhocctlAdhocId id{};
    id.type = SCE_NET_ADHOCCTL_ADHOCTYPE_PRODUCT_ID;
    std::memcpy(id.data, kProductId, SCE_NET_ADHOCCTL_ADHOCID_LEN);
    if (!check("sceNetAdhocctlInit", sceNetAdhocctlInit(&id))) {
        closeLocal();
        return nullptr;
    }
    adhocctlInit_ = true;

    // The system's dialog: the Vita to ad hoc (off its Wi-Fi network), the
    // group joined, or made if nobody is in it yet.
    SceNetAdhocctlGroupName group{};
    std::memcpy(group.data, kGroup, sizeof(kGroup) - 1);
    SceNetCheckDialogParam param;
    sceNetCheckDialogParamInit(&param);
    param.mode = SCE_NETCHECK_DIALOG_MODE_PSP_ADHOC_CONN;
    param.groupName = &group;
    if (!check("sceNetCheckDialogInit", sceNetCheckDialogInit(&param))) {
        closeLocal();
        return nullptr;
    }
    static_cast<VitaSystem&>(platform::system()).runDialog([] {
        sceNetCtlCheckCallback();
        return sceNetCheckDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING;
    });
    SceNetCheckDialogResult result{};
    sceNetCheckDialogGetResult(&result);
    sceNetCheckDialogTerm();
    {
        char line[96];
        std::snprintf(line, sizeof(line), "VitaNetwork: the ad-hoc dialog: result %d\n",
                      result.result);
        log(line);
    }
    if (result.result != SCE_COMMON_DIALOG_RESULT_OK) {
        log("VitaNetwork: ad hoc not joined (cancelled, or it failed)\n");
        closeLocal();
        return nullptr;
    }
    adhocJoined_ = true;
    int state = -1;
    sceNetCtlAdhocGetState(&state);
    SceNetAdhocctlParameter parameter{};
    char groupJoined[SCE_NET_ADHOCCTL_GROUPNAME_LEN + 1] = {};
    if (sceNetAdhocctlGetParameter(&parameter) >= 0)
        std::memcpy(groupJoined, parameter.groupName.data, SCE_NET_ADHOCCTL_GROUPNAME_LEN);
    SceNetEtherAddr self{};
    if (!check("sceNetAdhocctlGetEtherAddr", sceNetAdhocctlGetEtherAddr(&self)))
        sceNetGetMacAddress(&self, 0);
    char line[128];
    std::snprintf(line, sizeof(line),
                  "VitaNetwork: ad hoc state %d, group \"%s\", as %02x:%02x:%02x:%02x:%02x:%02x\n",
                  state, groupJoined, self.data[0], self.data[1], self.data[2], self.data[3],
                  self.data[4], self.data[5]);
    log(line);
    const int socket = sceNetAdhocPdpCreate(&self, port, kPdpBuffer, 0);
    if (!check("sceNetAdhocPdpCreate", socket)) {
        closeLocal();
        return nullptr;
    }
    log("VitaNetwork: ad hoc up, PDP socket open\n");
    return std::make_unique<LocalSocket>(socket);
}

void VitaNetwork::closeLocal()
{
    if (adhocJoined_) {
        sceNetCtlAdhocDisconnect(); // (the group left: the Vita's Wi-Fi again)
        adhocJoined_ = false;
    }
    if (adhocctlInit_) {
        sceNetAdhocctlTerm();
        adhocctlInit_ = false;
    }
    if (adhocInit_) {
        sceNetAdhocTerm();
        adhocInit_ = false;
    }
}

// --- Wi-Fi --------------------------------------------------------------------

bool VitaNetwork::connectInternet(const Progress& progress, int)
{
    if (!start())
        return false;
    // The system connects by itself (Wi-Fi on, a network saved): a moment
    // for it; still not (it lost the network, or ad hoc had it), the
    // system's network dialog connects it, as the PSP's does; then waited
    // for.
    auto waitFor = [&progress](int ms) {
        for (int waited = 0; !connected(); waited += 100) {
            if (waited >= ms || !progress())
                return false;
            sceKernelDelayThread(100 * 1000);
        }
        return true;
    };
    if (!waitFor(kOnItsOwnMs)) {
        log("VitaNetwork: Wi-Fi not connected: the system's network dialog\n");
        // (Its only mode that connects is PSN's: after connecting it goes on
        // to PlayStation Network, through HTTP and SSL. It crashed there
        // without them (a call to nothing in its own thread): they are
        // started, with the least it asks for, and it is closed as soon as
        // the Wi-Fi is up: only the connection is wanted.)
        startHttp();
        SceNetCheckDialogParam param;
        sceNetCheckDialogParamInit(&param);
        param.mode = SCE_NETCHECK_DIALOG_MODE_PSN;
        if (check("sceNetCheckDialogInit (Wi-Fi)", sceNetCheckDialogInit(&param))) {
            bool aborted = false;
            static_cast<VitaSystem&>(platform::system()).runDialog([&aborted] {
                if (!aborted && connected()) {
                    sceNetCheckDialogAbort();
                    aborted = true;
                }
                return sceNetCheckDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING;
            });
            SceNetCheckDialogResult result{};
            sceNetCheckDialogGetResult(&result);
            sceNetCheckDialogTerm();
            char line[80];
            std::snprintf(line, sizeof(line), "VitaNetwork: the network dialog: result %d\n",
                          result.result);
            log(line);
        }
        if (!waitFor(kConnectTimeoutMs)) {
            log("VitaNetwork: Wi-Fi not connected (is Wi-Fi on, with a network saved?)\n");
            return false;
        }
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
    sceNetSetsockopt(s, SCE_NET_SOL_SOCKET, SCE_NET_SO_BROADCAST, &on,
                     sizeof(on)); // (finding a game nearby)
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
    closeLocal();
    if (httpInit_) {
        sceHttpTerm();
        httpInit_ = false;
    }
    if (sslInit_) {
        sceSslTerm();
        sslInit_ = false;
    }
    if (adhocCallback_ >= 0 && ctlInit_)
        sceNetCtlAdhocUnregisterCallback(adhocCallback_);
    adhocCallback_ = -1;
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
