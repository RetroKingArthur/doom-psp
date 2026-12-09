// SPDX-License-Identifier: GPL-2.0-or-later
#include "net/net_extras.h"

#include <algorithm>
#include <utility>

namespace engine {

namespace {

constexpr unsigned kYours = 0xff; // (owner: the sender itself)
constexpr std::uint32_t kEveryMs = 1000;

void writePlayer(NetPacket& packet, unsigned owner, const NetPlayerInfo& info)
{
    packet.writeU16(kNetExtPlayer);
    packet.writeU8(owner);
    packet.writeBytes(info.id.data(), info.id.size());
    packet.writeU32(info.iconHash);
    packet.writeString(info.name.substr(0, NetPlayerInfo::kMaxName));
}

bool readPlayer(NetPacket& packet, unsigned& owner, NetPlayerInfo& info)
{
    unsigned hash = 0;
    if (!packet.readU8(owner) || !packet.readBytes(info.id.data(), info.id.size()) ||
        !packet.readU32(hash) || !packet.readSafeString(info.name))
        return false;
    info.iconHash = hash;
    info.name = info.name.substr(0, NetPlayerInfo::kMaxName);
    return true;
}

NetPacket iconPart(unsigned owner, std::size_t part, std::size_t parts,
                   const std::vector<std::uint8_t>& icon)
{
    const std::size_t from = part * NetPlayerInfo::kIconPart;
    const std::size_t size = std::min(NetPlayerInfo::kIconPart, icon.size() - from);
    NetPacket packet;
    packet.writeU16(kNetExtIcon);
    packet.writeU8(owner);
    packet.writeU8(static_cast<unsigned>(part));
    packet.writeU8(static_cast<unsigned>(parts));
    packet.writeBytes(icon.data() + from, size);
    return packet;
}

std::size_t partsOf(const std::vector<std::uint8_t>& icon)
{
    return (icon.size() + NetPlayerInfo::kIconPart - 1) / NetPlayerInfo::kIconPart;
}

// An icon's parts as they come: whole once every part is there.
bool addPart(std::vector<std::vector<std::uint8_t>>& parts, std::vector<std::uint8_t>& whole,
             unsigned part, unsigned count, const std::uint8_t* bytes, std::size_t size)
{
    if (count < 1 || part >= count || size == 0 || size > NetPlayerInfo::kIconPart ||
        count * NetPlayerInfo::kIconPart > NetPlayerInfo::kMaxIcon + NetPlayerInfo::kIconPart)
        return false;
    if (parts.size() != count)
        parts.assign(count, {});
    if (parts[part].empty())
        parts[part].assign(bytes, bytes + size);
    if (std::any_of(parts.begin(), parts.end(),
                    [](const std::vector<std::uint8_t>& p) { return p.empty(); }))
        return false;
    whole.clear();
    for (const auto& p : parts)
        whole.insert(whole.end(), p.begin(), p.end());
    parts.clear();
    return true;
}

} // namespace

std::uint32_t NetPlayerInfo::hashOf(const std::vector<std::uint8_t>& icon)
{
    std::uint32_t h = 2166136261u;
    for (const std::uint8_t b : icon)
        h = (h ^ b) * 16777619u;
    return h ? h : 1;
}

// --- A player's side ---------------------------------------------------------------

void NetExtrasClient::attach(NetClient* client)
{
    client_ = client;
    client_->setExtensionHandler(&NetExtrasClient::handle, this);
    info_.clear();
    icons_.clear();
    wanted_.clear();
    ticked_ = false;
    ping_ = 0;
    saveHash_ = 0;
    saveSize_ = 0;
    save_.clear();
    saveHave_.clear();
    saveCount_ = 0;
    saveDone_ = false;
    saveHaveDue_ = false;
}

void NetExtrasClient::setPlayer(const NetPlayerInfo::Id& id, const std::string& name,
                                const std::vector<std::uint8_t>& icon)
{
    own_.id = id;
    own_.name = name.substr(0, NetPlayerInfo::kMaxName);
    ownIcon_.assign(icon.begin(), icon.begin() + static_cast<std::ptrdiff_t>(std::min(
                                                     icon.size(), NetPlayerInfo::kMaxIcon)));
    own_.iconHash = ownIcon_.empty() ? 0 : NetPlayerInfo::hashOf(ownIcon_);
}

int NetExtrasClient::self() const
{
    if (!client_)
        return -1;
    if (client_->state() == NetClient::State::InGame)
        return client_->settings().consolePlayer;
    return client_->hasWaitData() ? client_->waitData().consolePlayer : -1;
}

void NetExtrasClient::run(std::uint32_t nowMs)
{
    nowMs_ = nowMs;
    if (!client_ || client_->protocol() != NetProtocol::PspDoom1)
        return;
    const NetClient::State state = client_->state();
    if (state != NetClient::State::WaitingLaunch && state != NetClient::State::WaitingStart &&
        state != NetClient::State::InGame)
        return;
    // The save's parts had: told as they come (at most every 200 ms), at
    // once when all have, and each second until the game starts.
    if (saveSize_ > 0 && state != NetClient::State::InGame &&
        ((saveHaveDue_ && nowMs - saveHaveSent_ >= 200) || nowMs - saveHaveSent_ >= kEveryMs))
        sendSaveHave(nowMs);
    if (ticked_ && nowMs - lastTick_ < kEveryMs)
        return;
    ticked_ = true;
    lastTick_ = nowMs;
    NetPacket player;
    writePlayer(player, kYours, own_);
    client_->sendToServer(player, nowMs);
    for (const int owner : wanted_) {
        NetPacket want;
        want.writeU16(kNetExtIconWant);
        want.writeU8(static_cast<unsigned>(owner));
        client_->sendToServer(want, nowMs);
    }
    NetPacket ping;
    ping.writeU16(kNetExtPing);
    ping.writeU32(nowMs);
    client_->sendToServer(ping, nowMs);
}

void NetExtrasClient::handle(void* context, unsigned type, NetPacket& packet)
{
    static_cast<NetExtrasClient*>(context)->onPacket(type, packet);
}

void NetExtrasClient::onPacket(unsigned type, NetPacket& packet)
{
    switch (type) {
    case kNetExtPlayer: {
        unsigned owner = 0;
        NetPlayerInfo info;
        if (readPlayer(packet, owner, info) && owner < kNetMaxPlayers)
            learn(static_cast<int>(owner), info);
        break;
    }
    case kNetExtIconWant: {
        // The server asks for ours.
        unsigned owner = 0;
        if (packet.readU8(owner) && owner == kYours && !ownIcon_.empty())
            for (std::size_t part = 0; part < partsOf(ownIcon_); ++part)
                client_->sendToServer(iconPart(kYours, part, partsOf(ownIcon_), ownIcon_), nowMs_);
        break;
    }
    case kNetExtIcon: {
        unsigned owner = 0;
        unsigned part = 0;
        unsigned parts = 0;
        if (packet.readU8(owner) && packet.readU8(part) && packet.readU8(parts) &&
            owner < kNetMaxPlayers)
            takeIcon(static_cast<int>(owner), part, parts, packet.data() + packet.position(),
                     packet.remaining());
        break;
    }
    case kNetExtPing: {
        unsigned time = 0;
        if (packet.readU32(time)) {
            NetPacket pong;
            pong.writeU16(kNetExtPong);
            pong.writeU32(time);
            client_->sendToServer(pong, nowMs_);
        }
        break;
    }
    case kNetExtPong: {
        unsigned time = 0;
        if (packet.readU32(time))
            ping_ = std::max<std::uint32_t>(nowMs_ - time, 1);
        break;
    }
    case kNetExtSave: {
        unsigned hash = 0;
        unsigned size = 0;
        unsigned part = 0;
        if (packet.readU32(hash) && packet.readU32(size) && packet.readU16(part))
            takeSavePart(hash, size, part, packet.data() + packet.position(), packet.remaining());
        break;
    }
    default:
        break;
    }
}

void NetExtrasClient::takeSavePart(std::uint32_t hash, std::uint32_t size, unsigned part,
                                   const std::uint8_t* bytes, std::size_t count)
{
    if (size == 0 || size > NetSave::kMaxSize || part >= NetSave::partsOf(size))
        return;
    if (hash != saveHash_ || size != saveSize_) {
        // (Another save than the one coming: begun again.)
        saveHash_ = hash;
        saveSize_ = size;
        save_.assign(size, 0);
        saveHave_.assign(NetSave::partsOf(size), false);
        saveCount_ = 0;
        saveDone_ = false;
    }
    const std::size_t from = part * NetSave::kPart;
    if (saveHave_[part] || count != std::min(NetSave::kPart, std::size_t{size} - from))
        return;
    std::copy(bytes, bytes + count, save_.begin() + static_cast<std::ptrdiff_t>(from));
    saveHave_[part] = true;
    ++saveCount_;
    saveHaveDue_ = true;
    if (saveCount_ < saveHave_.size())
        return;
    if (NetPlayerInfo::hashOf(save_) != saveHash_) {
        // (Not what was sent: every part asked for again.)
        saveHave_.assign(saveHave_.size(), false);
        saveCount_ = 0;
        return;
    }
    saveDone_ = true;
    sendSaveHave(nowMs_);
}

void NetExtrasClient::sendSaveHave(std::uint32_t nowMs)
{
    NetPacket have;
    have.writeU16(kNetExtSaveHave);
    have.writeU32(saveHash_);
    have.writeU16(static_cast<unsigned>(saveHave_.size()));
    for (std::size_t i = 0; i < saveHave_.size(); i += 8) {
        unsigned bits = 0;
        for (std::size_t b = 0; b < 8 && i + b < saveHave_.size(); ++b)
            if (saveHave_[i + b])
                bits |= 1U << b;
        have.writeU8(bits);
    }
    client_->sendToServer(have, nowMs);
    saveHaveSent_ = nowMs;
    saveHaveDue_ = false;
}

int NetExtrasClient::saveProgress() const
{
    if (saveDone_)
        return 100;
    return saveHave_.empty() ? 0 : static_cast<int>(saveCount_ * 100 / saveHave_.size());
}

// A player made known (or known again): their icon kept, else asked for.
void NetExtrasClient::learn(int player, const NetPlayerInfo& info)
{
    NetPlayerInfo& known = info_[player];
    const bool changed = known.id != info.id || known.iconHash != info.iconHash;
    known = info;
    const auto icon = icons_.find(player);
    const bool have = icon != icons_.end() && !icon->second.whole.empty();
    if (!changed && (have || info.iconHash == 0))
        return;
    if (changed)
        icons_.erase(player);
    wanted_.erase(std::remove(wanted_.begin(), wanted_.end(), player), wanted_.end());
    if (info.iconHash == 0 || info.id == own_.id)
        return; // (no icon; or this player, who has its own)
    std::vector<std::uint8_t> kept;
    if (store_ && store_->load(info.id, info.iconHash, kept) &&
        NetPlayerInfo::hashOf(kept) == info.iconHash) {
        icons_[player].whole = std::move(kept);
        return;
    }
    wanted_.push_back(player);
}

void NetExtrasClient::takeIcon(int owner, unsigned part, unsigned parts, const std::uint8_t* bytes,
                               std::size_t size)
{
    if (owner == self())
        return;
    IconParts& icon = icons_[owner];
    if (!icon.whole.empty())
        return;
    std::vector<std::uint8_t> whole;
    if (!addPart(icon.parts, whole, part, parts, bytes, size))
        return;
    const auto known = info_.find(owner);
    if (known == info_.end() || known->second.iconHash != NetPlayerInfo::hashOf(whole))
        return; // (not the icon it said it has: asked for again)
    icon.whole = std::move(whole);
    wanted_.erase(std::remove(wanted_.begin(), wanted_.end(), owner), wanted_.end());
    if (store_)
        store_->save(known->second.id, known->second.iconHash, icon.whole);
}

const NetPlayerInfo* NetExtrasClient::infoOf(int player) const
{
    if (player >= 0 && player == self())
        return &own_;
    const auto found = info_.find(player);
    return found == info_.end() ? nullptr : &found->second;
}

const std::vector<std::uint8_t>* NetExtrasClient::iconOf(int player) const
{
    if (player >= 0 && player == self())
        return ownIcon_.empty() ? nullptr : &ownIcon_;
    const auto found = icons_.find(player);
    return found == icons_.end() || found->second.whole.empty() ? nullptr : &found->second.whole;
}

// --- The server's side ---------------------------------------------------------------

void NetExtrasServer::attach(NetServer* server)
{
    server_ = server;
    server_->setExtensionHandler(&NetExtrasServer::handle, this);
    clients_.fill(Known());
    asked_.clear();
    ticked_ = false;
}

void NetExtrasServer::handle(void* context, int client, unsigned type, NetPacket& packet)
{
    static_cast<NetExtrasServer*>(context)->onPacket(client, type, packet);
}

void NetExtrasServer::sendIcon(int toClient, int owner, const std::vector<std::uint8_t>& icon)
{
    for (std::size_t part = 0; part < partsOf(icon); ++part)
        server_->sendToClient(
            toClient, iconPart(static_cast<unsigned>(owner), part, partsOf(icon), icon), nowMs_);
}

void NetExtrasServer::onPacket(int client, unsigned type, NetPacket& packet)
{
    if (client < 0 || client >= kNetMaxNodes)
        return;
    Known& known = clients_[static_cast<std::size_t>(client)];
    switch (type) {
    case kNetExtPlayer: {
        unsigned owner = 0;
        NetPlayerInfo info;
        if (!readPlayer(packet, owner, info))
            return;
        if (!known.told || known.info.id != info.id || known.info.iconHash != info.iconHash) {
            known.parts.clear();
            known.icon.clear();
        }
        known.info = std::move(info);
        known.told = true;
        break;
    }
    case kNetExtIconWant: {
        unsigned owner = 0;
        if (!packet.readU8(owner))
            return;
        const int ownerClient = server_->clientOfPlayer(static_cast<int>(owner));
        if (ownerClient < 0 || !server_->clientIsOurs(ownerClient))
            return;
        const Known& from = clients_[static_cast<std::size_t>(ownerClient)];
        if (!from.icon.empty()) {
            sendIcon(client, static_cast<int>(owner), from.icon);
            return;
        }
        // Not here yet: served once its owner has sent it.
        if (std::find(asked_.begin(), asked_.end(), std::make_pair(client, ownerClient)) ==
            asked_.end())
            asked_.emplace_back(client, ownerClient);
        NetPacket want;
        want.writeU16(kNetExtIconWant);
        want.writeU8(kYours);
        server_->sendToClient(ownerClient, want, nowMs_);
        break;
    }
    case kNetExtIcon: {
        unsigned owner = 0;
        unsigned part = 0;
        unsigned parts = 0;
        if (!packet.readU8(owner) || owner != kYours || !packet.readU8(part) ||
            !packet.readU8(parts) || !known.icon.empty())
            return;
        std::vector<std::uint8_t> whole;
        if (!addPart(known.parts, whole, part, parts, packet.data() + packet.position(),
                     packet.remaining()))
            return;
        if (!known.told || NetPlayerInfo::hashOf(whole) != known.info.iconHash)
            return;
        known.icon = std::move(whole);
        const int player = server_->playerOfClient(client);
        for (auto it = asked_.begin(); it != asked_.end();) {
            if (it->second == client) {
                if (player >= 0)
                    sendIcon(it->first, player, known.icon);
                it = asked_.erase(it);
            } else {
                ++it;
            }
        }
        break;
    }
    case kNetExtPing: {
        unsigned time = 0;
        if (packet.readU32(time)) {
            NetPacket pong;
            pong.writeU16(kNetExtPong);
            pong.writeU32(time);
            server_->sendToClient(client, pong, nowMs_);
        }
        break;
    }
    case kNetExtPong: {
        unsigned time = 0;
        if (packet.readU32(time))
            known.ping = std::max<std::uint32_t>(nowMs_ - time, 1);
        break;
    }
    case kNetExtSaveHave: {
        unsigned hash = 0;
        unsigned parts = 0;
        SaveSend& send = saveSends_[static_cast<std::size_t>(client)];
        if (!packet.readU32(hash) || hash != saveHash_ || !packet.readU16(parts) ||
            parts != send.have.size() || !wantsSave(client))
            return;
        for (std::size_t i = 0; i < parts; i += 8) {
            unsigned bits = 0;
            if (!packet.readU8(bits))
                return;
            for (std::size_t b = 0; b < 8 && i + b < parts; ++b)
                if ((bits & (1U << b)) && !send.have[i + b]) {
                    send.have[i + b] = true;
                    ++send.count;
                }
        }
        break;
    }
    default:
        break;
    }
}

void NetExtrasServer::setSave(const std::vector<std::uint8_t>& save, const NetTransport* transport)
{
    save_ = save.size() <= NetSave::kMaxSize ? save : std::vector<std::uint8_t>();
    saveHash_ = save_.empty() ? 0 : NetPlayerInfo::hashOf(save_);
    saveTransport_ = transport;
    saveSends_.fill(SaveSend());
}

bool NetExtrasServer::wantsSave(int client) const
{
    return !save_.empty() && server_ && server_->clientIsOurs(client) &&
           server_->transportOfClient(client) == saveTransport_ &&
           server_->state() != NetServer::State::InGame;
}

void NetExtrasServer::sendSave(int client, std::uint32_t nowMs)
{
    SaveSend& send = saveSends_[static_cast<std::size_t>(client)];
    const std::size_t parts = NetSave::partsOf(save_.size());
    if (send.have.size() != parts || send.since != server_->connectedAt(client)) {
        // (Someone new in the slot: from the first part.)
        send.since = server_->connectedAt(client);
        send.have.assign(parts, false);
        send.sentAt.assign(parts, 0);
        send.count = 0;
    }
    int sent = 0;
    for (std::size_t part = 0; part < parts && sent < NetSave::kPartsAtOnce; ++part) {
        if (send.have[part] ||
            (send.sentAt[part] != 0 && nowMs - send.sentAt[part] < NetSave::kResendMs))
            continue;
        const std::size_t from = part * NetSave::kPart;
        NetPacket packet;
        packet.writeU16(kNetExtSave);
        packet.writeU32(saveHash_);
        packet.writeU32(static_cast<unsigned>(save_.size()));
        packet.writeU16(static_cast<unsigned>(part));
        packet.writeBytes(save_.data() + from, std::min(NetSave::kPart, save_.size() - from));
        server_->sendToClient(client, packet, nowMs);
        send.sentAt[part] = nowMs != 0 ? nowMs : 1;
        ++sent;
    }
}

bool NetExtrasServer::saveDelivered() const
{
    int player = -1;
    return saveBehind(player) == 100;
}

int NetExtrasServer::saveBehind(int& player) const
{
    int least = 100;
    player = -1;
    for (int c = 0; c < kNetMaxNodes; ++c) {
        if (!wantsSave(c))
            continue;
        const SaveSend& send = saveSends_[static_cast<std::size_t>(c)];
        const std::size_t parts = NetSave::partsOf(save_.size());
        const bool current = send.have.size() == parts && send.since == server_->connectedAt(c);
        const int had = current ? static_cast<int>(send.count * 100 / parts) : 0;
        if (had < least || (had == least && had < 100 && player < 0)) {
            least = had;
            player = server_->playerOfClient(c);
        }
    }
    return least;
}

void NetExtrasServer::run(std::uint32_t nowMs)
{
    nowMs_ = nowMs;
    if (!server_)
        return;
    for (int c = 0; c < kNetMaxNodes; ++c)
        if (wantsSave(c))
            sendSave(c, nowMs);
    // Those gone (or not ours): forgotten.
    for (int c = 0; c < kNetMaxNodes; ++c)
        if (!server_->clientIsOurs(c) && clients_[static_cast<std::size_t>(c)].told)
            clients_[static_cast<std::size_t>(c)] = Known();
    if (ticked_ && nowMs - lastTick_ < kEveryMs)
        return;
    ticked_ = true;
    lastTick_ = nowMs;
    // Everyone of everyone, by player number; and a ping to each.
    for (int to = 0; to < kNetMaxNodes; ++to) {
        if (!server_->clientIsOurs(to))
            continue;
        for (int c = 0; c < kNetMaxNodes; ++c) {
            const Known& known = clients_[static_cast<std::size_t>(c)];
            const int player = server_->playerOfClient(c);
            if (!known.told || player < 0)
                continue;
            NetPacket packet;
            writePlayer(packet, static_cast<unsigned>(player), known.info);
            server_->sendToClient(to, packet, nowMs);
        }
        NetPacket ping;
        ping.writeU16(kNetExtPing);
        ping.writeU32(nowMs);
        server_->sendToClient(to, ping, nowMs);
    }
}

std::uint32_t NetExtrasServer::pingOf(int player) const
{
    const int client = server_ ? server_->clientOfPlayer(player) : -1;
    return client < 0 ? 0 : clients_[static_cast<std::size_t>(client)].ping;
}

} // namespace engine
