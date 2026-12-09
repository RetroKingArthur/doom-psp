// SPDX-License-Identifier: GPL-2.0-or-later
//
// PSP DOOM's extensions to Chocolate Doom's protocol (net_structs.h): what
// travels between our players beside the game, never to a Chocolate Doom
// player (only to those who named PSP_DOOM_1), in packet types Chocolate
// Doom ignores, through the server:
//
//   PLAYER (owner, an ID that stays the same, its icon's hash, a name):
//            each player tells the server who it is (owner 0xff: itself),
//            every second; the server tells everyone of everyone (owner:
//            the player's number).
//   ICON WANT (owner): a player without that icon (none kept under that ID
//            and hash: the IconStore) asks the server, which sends it, or
//            first asks its owner for it (ICON WANT 0xff).
//   ICON (owner, part, parts, bytes): an icon (d_icon's packed form), in
//            parts of at most kIconPart bytes.
//   PING (a time), every second, to the server (and the server to each
//            player), answered by PONG (the same time): the round trip.
//   SAVE (hash, size, part, bytes): a network game continuing a saved
//            game: the host's save, in parts of kSavePart bytes, to each
//            of our players from when it joins (before the start); parts
//            not had are sent again (every kSaveResendMs) until...
//   SAVE HAVE (hash, parts, a bit for each part had): ...a player says
//            it has them all (sent as parts come, and each second).
//
// Nothing here knows the game: NetExtrasClient rides on a NetClient,
// NetExtrasServer on a NetServer (their extension hooks).
#pragma once

#include "net/net_client.h"
#include "net/net_server.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace engine {

enum : unsigned
{
    kNetExtPlayer = kNetFirstExtension,
    kNetExtIconWant,
    kNetExtIcon,
    kNetExtPing,
    kNetExtPong,
    kNetExtSave,
    kNetExtSaveHave,
};

// A saved game as it travels (SAVE, SAVE HAVE).
struct NetSave
{
    static constexpr std::size_t kPart = 1024;
    static constexpr std::size_t kMaxSize = 1024 * kPart; // (a save is ~100-200 KB)
    static constexpr std::uint32_t kResendMs = 400;
    static constexpr int kPartsAtOnce = 8; // a run()'s most
    static std::size_t partsOf(std::size_t size) { return (size + kPart - 1) / kPart; }
};

// Who a player is.
struct NetPlayerInfo
{
    using Id = std::array<std::uint8_t, 8>;
    Id id{};
    std::string name;           // (at most kMaxName bytes)
    std::uint32_t iconHash = 0; // 0: no icon

    static constexpr std::size_t kMaxName = 16;
    static constexpr std::size_t kMaxIcon = 2048;
    static constexpr std::size_t kIconPart = 400;
    // An icon's hash, as PLAYER carries it (never 0).
    static std::uint32_t hashOf(const std::vector<std::uint8_t>& icon);
};

// Icons kept between games (a Memory Stick's), by their owner's ID and
// hash: one kept is not asked for again; one that comes is kept.
class NetIconStore
{
public:
    virtual ~NetIconStore() = default;
    virtual bool load(const NetPlayerInfo::Id& id, std::uint32_t hash,
                      std::vector<std::uint8_t>& icon) = 0;
    virtual void save(const NetPlayerInfo::Id& id, std::uint32_t hash,
                      const std::vector<std::uint8_t>& icon) = 0;
};

class NetExtrasClient
{
public:
    // Rides on `client` (its extension packets come here).
    void attach(NetClient* client);
    // Who this player is, and its icon (empty: none).
    void setPlayer(const NetPlayerInfo::Id& id, const std::string& name,
                   const std::vector<std::uint8_t>& icon);
    void setIconStore(NetIconStore* store) { store_ = store; }
    // Sends what is due (call after the client's run()).
    void run(std::uint32_t nowMs);

    // A player's (by number), once told; null else (or a Chocolate Doom
    // game). This player's own included.
    const NetPlayerInfo* infoOf(int player) const;
    // A player's icon once it has come (or was kept); null else.
    const std::vector<std::uint8_t>* iconOf(int player) const;
    // The last round trip to the server (ms); 0 until measured.
    std::uint32_t ping() const { return ping_; }
    // The host's saved game, if it continues one: whether one is coming,
    // how much of it has (0-100), and the whole once all has (its hash
    // checked).
    bool saveComing() const { return saveSize_ > 0; }
    int saveProgress() const;
    bool saveComplete() const { return saveDone_; }
    const std::vector<std::uint8_t>& save() const { return save_; }

private:
    struct IconParts
    {
        std::vector<std::vector<std::uint8_t>> parts;
        std::vector<std::uint8_t> whole;
    };
    static void handle(void* context, unsigned type, NetPacket& packet);
    void onPacket(unsigned type, NetPacket& packet);
    void learn(int player, const NetPlayerInfo& info);
    void takeIcon(int owner, unsigned part, unsigned parts, const std::uint8_t* bytes,
                  std::size_t size);
    void takeSavePart(std::uint32_t hash, std::uint32_t size, unsigned part,
                      const std::uint8_t* bytes, std::size_t count);
    void sendSaveHave(std::uint32_t nowMs);
    int self() const;

    NetClient* client_ = nullptr;
    NetIconStore* store_ = nullptr;
    NetPlayerInfo own_;
    std::vector<std::uint8_t> ownIcon_;
    std::map<int, NetPlayerInfo> info_;
    std::map<int, IconParts> icons_;
    std::vector<int> wanted_;
    bool ticked_ = false;
    std::uint32_t lastTick_ = 0;
    std::uint32_t nowMs_ = 0;
    std::uint32_t ping_ = 0;
    std::uint32_t saveHash_ = 0;
    std::uint32_t saveSize_ = 0;
    std::vector<std::uint8_t> save_;
    std::vector<bool> saveHave_;
    std::size_t saveCount_ = 0; // parts had
    bool saveDone_ = false;
    bool saveHaveDue_ = false;
    std::uint32_t saveHaveSent_ = 0;
};

class NetExtrasServer
{
public:
    // Rides on `server`.
    void attach(NetServer* server);
    // Sends what is due (call after the server's run()).
    void run(std::uint32_t nowMs);
    // The last round trip to a player (ms; our players only); 0 until
    // measured.
    std::uint32_t pingOf(int player) const;
    // A network game continuing a saved game: the save, sent to each of
    // our players that came through `transport` (the network's: not the
    // host's own player nor its bots, who have it) while the game has not
    // started. Empty: none.
    void setSave(const std::vector<std::uint8_t>& save, const NetTransport* transport);
    // Whether every such player has all of it; if not, how far the one
    // furthest behind is (0-100) and its player number (-1: not yet one).
    bool saveDelivered() const;
    int saveBehind(int& player) const;

private:
    struct Known
    {
        bool told = false;
        NetPlayerInfo info;
        std::vector<std::vector<std::uint8_t>> parts;
        std::vector<std::uint8_t> icon; // whole, once it has come
        std::uint32_t ping = 0;
    };
    // The save's way to one player (since it connected at `since`).
    struct SaveSend
    {
        std::uint32_t since = 0;
        std::vector<bool> have;
        std::vector<std::uint32_t> sentAt; // 0: never
        std::size_t count = 0;             // parts it has
    };
    bool wantsSave(int client) const;
    void sendSave(int client, std::uint32_t nowMs);
    static void handle(void* context, int client, unsigned type, NetPacket& packet);
    void onPacket(int client, unsigned type, NetPacket& packet);
    void sendIcon(int toClient, int owner, const std::vector<std::uint8_t>& icon);

    NetServer* server_ = nullptr;
    std::array<Known, kNetMaxNodes> clients_{};
    std::vector<std::uint8_t> save_;
    std::uint32_t saveHash_ = 0;
    const NetTransport* saveTransport_ = nullptr;
    std::array<SaveSend, kNetMaxNodes> saveSends_{};
    // Who asked for whose icon (client slots), served once it has come.
    std::vector<std::pair<int, int>> asked_;
    bool ticked_ = false;
    std::uint32_t lastTick_ = 0;
    std::uint32_t nowMs_ = 0;
};

} // namespace engine
