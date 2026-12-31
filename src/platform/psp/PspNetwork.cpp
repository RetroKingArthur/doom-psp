// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspNetwork.h"

#include "GuContext.h"
#include "PspDialogs.h"
#include "PspTls.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_adhoc.h>
#include <pspnet_adhocctl.h>
#include <pspnet_apctl.h>
#include <psputility_netparam.h>
#include <psputility_sysparam.h>
#include <pspnet_inet.h>
#include <pspnet_resolver.h>
#include <psputility.h>
#include <sys/select.h>
#include <sys/socket.h>

#include <cstdio>
#include <cstring>
#include <iterator>

namespace psp {

namespace {

constexpr unsigned int kSocketBuffer = 0x4000;
constexpr int kAdhocctlConnected = 1; // sceNetAdhocctlGetState

// Ad-hoc products are identified by a 9-character id; consoles only meet
// others running the same id.
constexpr char kProductId[] = "DOOMPSP00";
// Every console of this game meets in this group (up to 8 characters).
constexpr char kGroup[] = "DOOMPSP";

// How long a Wi-Fi connection may take without the system's dialog.
constexpr int kConnectTimeoutMs = 30000;

// Logs a failed step with its SCE error code; returns whether it succeeded.
bool check(const char* step, int result)
{
    if (result >= 0)
        return true;
    char line[96];
    std::snprintf(line, sizeof(line), "PspNetwork: %s failed (0x%08x)\n", step,
                  static_cast<unsigned>(result));
    platform::system().log(line);
    return false;
}

void log(const char* message)
{
    platform::system().log(message);
}

class LocalSocket final : public platform::DatagramSocket
{
public:
    LocalSocket(PspNetwork& network, int socket) : network_(network), socket_(socket) {}
    ~LocalSocket() override
    {
        sceNetAdhocPdpDelete(socket_, 0);
        network_.closeStack();
    }
    LocalSocket(const LocalSocket&) = delete;
    LocalSocket& operator=(const LocalSocket&) = delete;

    void send(const platform::NetAddress& to, const void* data, std::size_t size) override
    {
        // Not waiting first; the radio still busy with the one before
        // (WOULD_BLOCK: the packet would be lost, the game's commands late,
        // half the tics a second), sent again waiting kSendWaitUs at most.
        auto* mac = const_cast<unsigned char*>(to.bytes);
        auto* bytes = const_cast<void*>(data);
        const auto length = static_cast<unsigned>(size);
        int sent = sceNetAdhocPdpSend(socket_, mac, to.port, bytes, length, 0, 1);
        if (sent == kWouldBlock) {
            const SceUInt64 start = sceKernelGetSystemTimeWide();
            sent = sceNetAdhocPdpSend(socket_, mac, to.port, bytes, length, kSendWaitUs, 0);
            ++waited_;
            waitedUs_ += sceKernelGetSystemTimeWide() - start;
        }
        if (sent < 0)
            failed(sent);
        // (Logged every kReportEvery sends: how many the radio took only
        // after a wait, how long, how many it never took.)
        if (++sends_ % kReportEvery == 0) {
            char line[128];
            std::snprintf(line, sizeof(line),
                          "PspNetwork: ad hoc sends: %u, %u waited for (%u us each), %u failed\n",
                          kReportEvery, waited_,
                          waited_ ? static_cast<unsigned>(waitedUs_ / waited_) : 0u, failures_);
            platform::system().log(line);
            waited_ = 0;
            waitedUs_ = 0;
        }
    }

    int receive(void* data, std::size_t capacity, platform::NetAddress& from) override
    {
        unsigned char mac[6] = {};
        unsigned short port = 0;
        int length = static_cast<int>(capacity);
        if (sceNetAdhocPdpRecv(socket_, mac, &port, data, &length, 0, 1) < 0 || length <= 0)
            return -1;
        from = platform::NetAddress();
        std::memcpy(from.bytes, mac, 6);
        from.port = port;
        return length;
    }

private:
    static constexpr int kWouldBlock = static_cast<int>(0x80410709u);
    static constexpr unsigned kSendWaitUs = 5000;
    static constexpr unsigned kReportEvery = 500;

    // (Logged: the first, then every hundredth.)
    void failed(int error)
    {
        if (failures_++ % 100 != 0)
            return;
        char line[96];
        std::snprintf(line, sizeof(line), "PspNetwork: ad hoc send failed (0x%08x), %u so far\n",
                      static_cast<unsigned>(error), failures_);
        platform::system().log(line);
    }

    PspNetwork& network_;
    int socket_;
    unsigned failures_ = 0;
    unsigned sends_ = 0, waited_ = 0;
    SceUInt64 waitedUs_ = 0;
};

class UdpSocket final : public platform::DatagramSocket
{
public:
    explicit UdpSocket(int socket) : socket_(socket) {}
    ~UdpSocket() override { sceNetInetClose(socket_); }
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    void send(const platform::NetAddress& to, const void* data, std::size_t size) override
    {
        sockaddr_in addr{};
        addr.sin_len = sizeof(addr);
        addr.sin_family = AF_INET;
        addr.sin_port = htons(to.port);
        std::memcpy(&addr.sin_addr, to.bytes, 4);
        sceNetInetSendto(socket_, data, size, 0, reinterpret_cast<const sockaddr*>(&addr),
                         sizeof(addr));
    }

    int receive(void* data, std::size_t capacity, platform::NetAddress& from) override
    {
        sockaddr_in addr{};
        socklen_t length = sizeof(addr);
        // (MSG_DONTWAIT as well as the socket's non-blocking mode.)
        const int got = static_cast<int>(sceNetInetRecvfrom(
            socket_, data, capacity, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&addr), &length));
        if (got <= 0)
            return -1;
        from = platform::NetAddress();
        std::memcpy(from.bytes, &addr.sin_addr, 4);
        from.port = ntohs(addr.sin_port);
        return got;
    }

private:
    int socket_;
};

// A connection (TCP). The system tells "nothing now" and "gone" apart only
// by its error number, not the same on every firmware: those known to mean
// gone say so, the rest "nothing now" (who asks gives up after a while).
class TcpSocket final : public platform::StreamSocket
{
public:
    // connecting: not up yet (connect() has begun it).
    explicit TcpSocket(int socket, bool connecting = false)
        : socket_(socket), connecting_(connecting)
    {}
    ~TcpSocket() override
    {
        sceNetInetShutdown(socket_, 1); // (what was sent still arrives)
        sceNetInetClose(socket_);
    }
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    int receive(void* data, std::size_t capacity) override
    {
        if (const int state = up(); state <= 0)
            return state;
        const int got = static_cast<int>(sceNetInetRecv(socket_, data, capacity, MSG_DONTWAIT));
        if (got > 0)
            return got;
        return got == 0 || gone() ? -1 : 0;
    }

    int send(const void* data, std::size_t size) override
    {
        if (const int state = up(); state <= 0)
            return state;
        const int sent = static_cast<int>(sceNetInetSend(socket_, data, size, MSG_DONTWAIT));
        if (sent >= 0)
            return sent;
        return gone() ? -1 : 0;
    }

private:
    // 1: up; 0: not yet; -1: it cannot be.
    int up()
    {
        if (!connecting_)
            return 1;
        // (The system's sets are of 256 sockets, 32 bytes, all of them
        // written; the C library's fd_set is of 64.)
        std::uint32_t ready[8] = {};
        const auto word = static_cast<std::size_t>(socket_) / 32;
        const std::uint32_t bit = 1u << (static_cast<unsigned>(socket_) % 32);
        if (word >= std::size(ready))
            return -1;
        ready[word] = bit;
        SceNetInetTimeval none{};
        if (sceNetInetSelect(socket_ + 1, nullptr, reinterpret_cast<fd_set*>(ready), nullptr,
                             &none) <= 0 ||
            !(ready[word] & bit))
            return 0;
        int error = 0;
        socklen_t length = sizeof(error);
        if (sceNetInetGetsockopt(socket_, SOL_SOCKET, SO_ERROR, &error, &length) < 0 || error)
            return -1;
        connecting_ = false;
        return 1;
    }

    static bool gone()
    {
        constexpr int kBrokenPipe = 32, kReset = 104, kNotConnected = 107;
        const int error = sceNetInetGetErrno();
        return error == kBrokenPipe || error == kReset || error == kNotConnected;
    }

    int socket_;
    bool connecting_;
};

class TcpListener final : public platform::StreamListener
{
public:
    explicit TcpListener(int socket) : socket_(socket) {}
    ~TcpListener() override { sceNetInetClose(socket_); }
    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;

    std::unique_ptr<platform::StreamSocket> accept() override
    {
        sockaddr_in from{};
        socklen_t length = sizeof(from);
        const int s = sceNetInetAccept(socket_, reinterpret_cast<sockaddr*>(&from), &length);
        if (s < 0)
            return nullptr;
        const int on = 1;
        sceNetInetSetsockopt(s, SOL_SOCKET, SO_NONBLOCK, &on, sizeof(on));
        return std::make_unique<TcpSocket>(s);
    }

private:
    int socket_;
};

// The C library's socket support (read, write and close on a socket) asks
// for these calls too, after everything else is linked: their stubs then
// land after other modules' and split sceNetInet's imports, which the
// import table cannot hold (calls went to the wrong functions). Named here,
// they link with the rest of sceNetInet.
__attribute__((used)) const void* const kSceNetInetLinkedTogether[] = {
    reinterpret_cast<const void*>(&sceNetInetRecv),
    reinterpret_cast<const void*>(&sceNetInetSend),
    reinterpret_cast<const void*>(&sceNetInetGetErrno),
};

int apctlState()
{
    int state = PSP_NET_APCTL_STATE_DISCONNECTED;
    sceNetApctlGetState(&state);
    return state;
}

} // namespace

PspNetwork::~PspNetwork()
{
    closeStack();
}

// --- Local wireless --------------------------------------------------------

bool PspNetwork::startLocal()
{
    if (!check("load net common module", sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON)))
        return false;
    commonLoaded_ = true;
    if (!check("load net adhoc module", sceUtilityLoadNetModule(PSP_NET_MODULE_ADHOC)))
        return false;
    adhocLoaded_ = true;

    if (!check("sceNetInit", sceNetInit(128 * 1024, 42, 4 * 1024, 42, 4 * 1024)))
        return false;
    netInit_ = true;

    if (!check("sceNetAdhocInit", sceNetAdhocInit()))
        return false;
    adhocInit_ = true;

    // The channel: AUTOMATIC meets no PS Vita (its PSP ad hoc is on a
    // channel of its own): channel 1 while ad hoc is up, AUTOMATIC again
    // after (closeStack). A channel chosen in the settings stays.
    int channel = PSP_SYSTEMPARAM_ADHOC_CHANNEL_AUTOMATIC;
    if (sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_ADHOC_CHANNEL, &channel) >= 0 &&
        channel == PSP_SYSTEMPARAM_ADHOC_CHANNEL_AUTOMATIC &&
        check("ad hoc channel 1", sceUtilitySetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_ADHOC_CHANNEL,
                                                              PSP_SYSTEMPARAM_ADHOC_CHANNEL_1))) {
        channelSet_ = true;
        log("PspNetwork: ad hoc on channel 1 (AUTOMATIC in the settings)\n");
    }
    // WLAN power save: the radio asleep between beacons holds what comes
    // and gives it all at once (a game's commands late, in bursts: half
    // the tics a second): off while ad hoc is up, on again after.
    int powerSave = PSP_SYSTEMPARAM_WLAN_POWERSAVE_OFF;
    if (sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_WLAN_POWERSAVE, &powerSave) >= 0 &&
        powerSave == PSP_SYSTEMPARAM_WLAN_POWERSAVE_ON &&
        check("WLAN power save off",
              sceUtilitySetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_WLAN_POWERSAVE,
                                          PSP_SYSTEMPARAM_WLAN_POWERSAVE_OFF))) {
        powerSaveSet_ = true;
        log("PspNetwork: WLAN power save off while ad hoc is up\n");
    }

    productStruct product{};
    product.unknown = 0;
    std::memcpy(product.product, kProductId, sizeof(product.product));
    if (!check("sceNetAdhocctlInit", sceNetAdhocctlInit(32 * 1024, 0x20, &product)))
        return false;
    ctlInit_ = true;
    return true;
}

std::unique_ptr<platform::DatagramSocket> PspNetwork::openLocal(std::uint16_t port,
                                                                const Progress& progress)
{
    closeStack();
    if (!startLocal()) {
        closeStack();
        return nullptr;
    }
    // (BUSY: the library not ready yet, just started or just left a group;
    // asked again, as games do, for up to kBusyTries tenths of a second.)
    constexpr int kAdhocctlBusy = static_cast<int>(0x80410b10u);
    constexpr int kBusyTries = 100;
    int connected = sceNetAdhocctlConnect(kGroup);
    for (int tries = 0; connected == kAdhocctlBusy && tries < kBusyTries; ++tries) {
        if (tries == 0)
            platform::system().log("PspNetwork: ad hoc busy, asking again\n");
        if (!progress()) {
            closeStack();
            return nullptr;
        }
        sceKernelDelayThread(100 * 1000);
        connected = sceNetAdhocctlConnect(kGroup);
    }
    if (!check("sceNetAdhocctlConnect", connected)) {
        closeStack();
        return nullptr;
    }
    adhocConnected_ = true;
    // Wait for the group to come up.
    for (;;) {
        int state = 0;
        sceNetAdhocctlGetState(&state);
        if (state == kAdhocctlConnected)
            break;
        if (!progress()) {
            closeStack();
            return nullptr;
        }
        sceKernelDelayThread(100 * 1000);
    }
    unsigned char self[6] = {};
    sceNetGetLocalEtherAddr(self);
    const int socket = sceNetAdhocPdpCreate(self, port, kSocketBuffer, 0);
    if (!check("sceNetAdhocPdpCreate", socket)) {
        closeStack();
        return nullptr;
    }
    return std::make_unique<LocalSocket>(*this, socket);
}

// --- Wi-Fi -----------------------------------------------------------------

bool PspNetwork::startInternet()
{
    if (!check("load net common module", sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON)))
        return false;
    commonLoaded_ = true;
    if (!check("load net inet module", sceUtilityLoadNetModule(PSP_NET_MODULE_INET)))
        return false;
    inetLoaded_ = true;

    char line[96];
    std::snprintf(line, sizeof(line), "PspNetwork: %u KB free outside the heap, %u in one piece\n",
                  static_cast<unsigned>(sceKernelTotalFreeMemSize() / 1024),
                  static_cast<unsigned>(sceKernelMaxFreeMemSize() / 1024));
    log(line);
    if (!check("sceNetInit", sceNetInit(128 * 1024, 42, 4 * 1024, 42, 4 * 1024)))
        return false;
    netInit_ = true;
    if (!check("sceNetInetInit", sceNetInetInit()))
        return false;
    inetInit_ = true;
    if (!check("sceNetApctlInit", sceNetApctlInit(0x8000, 48)))
        return false;
    apctlInit_ = true;
    return true;
}

// The saved connection in use: its name in Network Settings.
std::string PspNetwork::connectionName()
{
    if (!inetInit_ || apctlState() != PSP_NET_APCTL_STATE_GOT_IP)
        return {};
    SceNetApctlInfo info{};
    if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_PROFILE_NAME, &info) < 0)
        return {};
    info.name[sizeof(info.name) - 1] = 0;
    return info.name;
}

// The saved connections are numbered 1 to 10 in Network Settings (as
// sceNetApctlConnect takes them); a gap is a connection deleted.
std::vector<std::string> PspNetwork::connectionNames()
{
    std::vector<std::string> names;
    for (int number = 1; number <= 10; ++number) {
        netData data{};
        if (sceUtilityCheckNetParam(number) != 0 ||
            sceUtilityGetNetParam(number, PSP_NETPARAM_NAME, &data) < 0) {
            names.emplace_back();
            continue;
        }
        data.asString[sizeof(data.asString) - 1] = 0;
        names.emplace_back(data.asString);
    }
    while (!names.empty() && names.back().empty())
        names.pop_back();
    return names;
}

int PspNetwork::connectionNumber(const std::string& name)
{
    if (name.empty())
        return 0;
    const std::vector<std::string> names = connectionNames();
    for (std::size_t i = 0; i < names.size(); ++i)
        if (names[i] == name)
            return static_cast<int>(i) + 1;
    return 0;
}

namespace {
unsigned nowMs()
{
    return static_cast<unsigned>(sceKernelGetSystemTimeWide() / 1000);
}
} // namespace

bool PspNetwork::beginInternet(int connection)
{
    if (pending_ || (inetInit_ && apctlState() == PSP_NET_APCTL_STATE_GOT_IP))
        return true;
    closeStack();
    if (connection <= 0 || !startInternet()) {
        closeStack();
        return false;
    }
    char line[80];
    std::snprintf(line, sizeof(line),
                  "PspNetwork: connecting with connection %d (in the background)\n", connection);
    log(line);
    if (!check("sceNetApctlConnect", sceNetApctlConnect(connection))) {
        closeStack();
        return false;
    }
    apctlConnected_ = true;
    pending_ = true;
    pendingSince_ = nowMs();
    return true;
}

platform::Network::Connecting PspNetwork::connecting()
{
    if (!pending_)
        return inetInit_ && apctlState() == PSP_NET_APCTL_STATE_GOT_IP ? Connecting::Up
                                                                       : Connecting::No;
    if (apctlState() == PSP_NET_APCTL_STATE_GOT_IP) {
        pending_ = false;
        SceNetApctlInfo info{};
        if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP, &info) >= 0) {
            char line[64];
            std::snprintf(line, sizeof(line), "PspNetwork: Wi-Fi connected, %s\n", info.ip);
            log(line);
        }
        return Connecting::Up;
    }
    if (static_cast<int>(nowMs() - pendingSince_) > kConnectTimeoutMs) {
        log("PspNetwork: Wi-Fi not connected (in the background)\n");
        closeStack(); // (pending_ too)
        return Connecting::Failed;
    }
    return Connecting::Yes;
}

bool PspNetwork::connectInternet(const Progress& progress, int connection)
{
    // A connection begun in the background: what is left of it.
    if (pending_) {
        Connecting state = connecting();
        while (state == Connecting::Yes) {
            if (!progress()) {
                closeStack();
                return false;
            }
            sceKernelDelayThread(100 * 1000);
            state = connecting();
        }
        if (state == Connecting::Up)
            return true;
    }
    if (inetInit_ && apctlState() == PSP_NET_APCTL_STATE_GOT_IP)
        return true;
    closeStack();
    if (!startInternet()) {
        closeStack();
        return false;
    }

    // The system's own dialog: the player picks a connection (or the last
    // one is used) and it connects, showing how it goes. With a connection
    // given (-wifi <n>), that one directly.
    pspUtilityNetconfData data{};
    initDialogCommon(data.base, sizeof(data));
    data.action = PSP_NETCONF_ACTION_CONNECTAP;
    if (connection <= 0 && sceUtilityNetconfInitStart(&data) >= 0) {
        GuContext::instance().runModal([] {
            switch (sceUtilityNetconfGetStatus()) {
            case PSP_UTILITY_DIALOG_VISIBLE:
                sceUtilityNetconfUpdate(1);
                break;
            case PSP_UTILITY_DIALOG_QUIT:
                sceUtilityNetconfShutdownStart();
                break;
            case PSP_UTILITY_DIALOG_NONE:
                return false;
            default:
                break;
            }
            return true;
        });
    } else {
        // Without the dialog: that connection (else the first) in the
        // system's settings.
        if (connection <= 0)
            connection = 1;
        char line[64];
        std::snprintf(line, sizeof(line), "PspNetwork: connecting with connection %d\n",
                      connection);
        log(line);
        if (!check("sceNetApctlConnect", sceNetApctlConnect(connection))) {
            closeStack();
            return false;
        }
        for (int waited = 0; waited < kConnectTimeoutMs; waited += 100) {
            if (apctlState() == PSP_NET_APCTL_STATE_GOT_IP || !progress())
                break;
            sceKernelDelayThread(100 * 1000);
        }
    }
    apctlConnected_ = true;
    if (apctlState() != PSP_NET_APCTL_STATE_GOT_IP) {
        log("PspNetwork: Wi-Fi not connected\n");
        closeStack();
        return false;
    }
    SceNetApctlInfo info{};
    if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP, &info) >= 0) {
        char line[64];
        std::snprintf(line, sizeof(line), "PspNetwork: Wi-Fi connected, %s\n", info.ip);
        log(line);
    }
    return true;
}

std::unique_ptr<platform::DatagramSocket> PspNetwork::openUdp(std::uint16_t port)
{
    if (!inetInit_)
        return nullptr;
    // The system's calls themselves (sceNetInet*), not the C library's
    // socket(): its stubs, linked in late, scrambled the module's imports.
    const int s = sceNetInetSocket(AF_INET, SOCK_DGRAM, 0);
    if (!check("socket", s))
        return nullptr;
    const int on = 1;
    sceNetInetSetsockopt(s, SOL_SOCKET, SO_NONBLOCK, &on, sizeof(on));
    sceNetInetSetsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on)); // finding a game nearby
    sockaddr_in addr{};
    addr.sin_len = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (!check("bind", sceNetInetBind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)))) {
        sceNetInetClose(s);
        return nullptr;
    }
    return std::make_unique<UdpSocket>(s);
}

std::unique_ptr<platform::StreamListener> PspNetwork::listen(std::uint16_t port)
{
    if (!inetInit_)
        return nullptr;
    const int s = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
    if (!check("stream socket", s))
        return nullptr;
    const int on = 1;
    sceNetInetSetsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    sockaddr_in addr{};
    addr.sin_len = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (!check("bind (stream)",
               sceNetInetBind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr))) ||
        !check("listen", sceNetInetListen(s, 8))) {
        sceNetInetClose(s);
        return nullptr;
    }
    sceNetInetSetsockopt(s, SOL_SOCKET, SO_NONBLOCK, &on, sizeof(on));
    return std::make_unique<TcpListener>(s);
}

std::unique_ptr<platform::StreamSocket> PspNetwork::connect(const std::string& host,
                                                            std::uint16_t port, bool secure)
{
    platform::NetAddress to;
    if (!inetInit_ || !resolve(host, to))
        return nullptr;
    const int s = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
    if (!check("stream socket", s))
        return nullptr;
    const int on = 1;
    sceNetInetSetsockopt(s, SOL_SOCKET, SO_NONBLOCK, &on, sizeof(on));
    const int room = 64 * 1024; // (what arrives while the screen is drawn)
    sceNetInetSetsockopt(s, SOL_SOCKET, SO_RCVBUF, &room, sizeof(room));
    sockaddr_in addr{};
    addr.sin_len = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    std::memcpy(&addr.sin_addr, to.bytes, 4);
    // (It does not wait: "in progress" is what it says; what else went wrong
    // shows as it is used.)
    sceNetInetConnect(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    auto socket = std::make_unique<TcpSocket>(s, true);
    if (!secure)
        return socket;
    return makeSecure(std::move(socket), host);
}

bool PspNetwork::resolve(const std::string& host, platform::NetAddress& address)
{
    in_addr addr{};
    if (inet_aton(host.c_str(), &addr) == 0) {
        // A name: the resolver (DNS).
        int resolver = -1;
        char buffer[1024];
        if (!check("sceNetResolverCreate", sceNetResolverCreate(&resolver, buffer, sizeof(buffer))))
            return false;
        const int found = sceNetResolverStartNtoA(resolver, host.c_str(), &addr, 2, 3);
        sceNetResolverDelete(resolver);
        if (!check("resolve", found))
            return false;
    }
    std::memcpy(address.bytes, &addr, 4);
    return true;
}

bool PspNetwork::localAddress(platform::NetAddress& address)
{
    SceNetApctlInfo info{};
    if (!inetInit_ || sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP, &info) < 0)
        return false;
    in_addr addr{};
    if (inet_aton(info.ip, &addr) == 0)
        return false;
    std::memcpy(address.bytes, &addr, 4);
    return true;
}

platform::NetAddress PspNetwork::broadcast(bool local, std::uint16_t port)
{
    platform::NetAddress address;
    // Local wireless: every console of the group; Wi-Fi: the network's.
    std::memset(address.bytes, 0xff, local ? 6 : 4);
    address.port = port;
    return address;
}

// --- Both ------------------------------------------------------------------

void PspNetwork::closeStack()
{
    pending_ = false;
    if (apctlConnected_) {
        sceNetApctlDisconnect();
        apctlConnected_ = false;
    }
    if (apctlInit_) {
        sceNetApctlTerm();
        apctlInit_ = false;
    }
    if (inetInit_) {
        sceNetInetTerm();
        inetInit_ = false;
    }
    if (adhocConnected_) {
        sceNetAdhocctlDisconnect();
        adhocConnected_ = false;
    }
    if (ctlInit_) {
        sceNetAdhocctlTerm();
        ctlInit_ = false;
    }
    if (adhocInit_) {
        sceNetAdhocTerm();
        adhocInit_ = false;
    }
    if (channelSet_) {
        sceUtilitySetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_ADHOC_CHANNEL,
                                    PSP_SYSTEMPARAM_ADHOC_CHANNEL_AUTOMATIC);
        channelSet_ = false;
    }
    if (powerSaveSet_) {
        sceUtilitySetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_WLAN_POWERSAVE,
                                    PSP_SYSTEMPARAM_WLAN_POWERSAVE_ON);
        powerSaveSet_ = false;
    }
    if (netInit_) {
        sceNetTerm();
        netInit_ = false;
    }
    if (inetLoaded_) {
        sceUtilityUnloadNetModule(PSP_NET_MODULE_INET);
        inetLoaded_ = false;
    }
    if (adhocLoaded_) {
        sceUtilityUnloadNetModule(PSP_NET_MODULE_ADHOC);
        adhocLoaded_ = false;
    }
    if (commonLoaded_) {
        sceUtilityUnloadNetModule(PSP_NET_MODULE_COMMON);
        commonLoaded_ = false;
    }
}

} // namespace psp
