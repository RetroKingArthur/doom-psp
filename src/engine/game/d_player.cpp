// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_player.h"

#include "game/m_misc.h"
#include "game/m_settings.h"
#include "platform/Platform.h"

#include <cctype>
#include <cstdio>
#include <random>

namespace engine {

namespace {

std::string idPath()
{
    return platform::fileSystem().saveDirectory() + "player.id";
}

std::string toHex(const std::uint8_t* bytes, std::size_t size)
{
    std::string text;
    char two[3];
    for (std::size_t i = 0; i < size; ++i) {
        std::snprintf(two, sizeof(two), "%02x", bytes[i]);
        text += two;
    }
    return text;
}

bool fromHex(const std::string& text, NetPlayerInfo::Id& id)
{
    if (text.size() < id.size() * 2)
        return false;
    auto digit = [](char c) {
        return c >= '0' && c <= '9'   ? c - '0'
               : c >= 'a' && c <= 'f' ? c - 'a' + 10
               : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                      : -1;
    };
    for (std::size_t i = 0; i < id.size(); ++i) {
        const int high = digit(text[i * 2]), low = digit(text[i * 2 + 1]);
        if (high < 0 || low < 0)
            return false;
        id[i] = static_cast<std::uint8_t>(high << 4 | low);
    }
    return true;
}

std::string readText(const std::string& path)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file || file->size() > 256)
        return {};
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    return file->readExact(text.data(), text.size()) ? text : std::string();
}

// Icons in players/<id>-<hash>.icon.
class StickStore final : public NetIconStore
{
public:
    bool load(const NetPlayerInfo::Id& id, std::uint32_t hash,
              std::vector<std::uint8_t>& icon) override
    {
        auto file = platform::fileSystem().open(path(id, hash), platform::File::Mode::Read);
        if (!file || file->size() <= 0 ||
            file->size() > static_cast<std::int64_t>(NetPlayerInfo::kMaxIcon))
            return false;
        icon.resize(static_cast<std::size_t>(file->size()));
        return file->readExact(icon.data(), icon.size());
    }

    void save(const NetPlayerInfo::Id& id, std::uint32_t hash,
              const std::vector<std::uint8_t>& icon) override
    {
        platform::fileSystem().makeDirectory(platform::fileSystem().saveDirectory() + "players");
        M_WriteFile(path(id, hash).c_str(), icon.data(), static_cast<int>(icon.size()));
    }

private:
    static std::string path(const NetPlayerInfo::Id& id, std::uint32_t hash)
    {
        char text[16];
        std::snprintf(text, sizeof(text), "-%08x.icon", static_cast<unsigned>(hash));
        return platform::fileSystem().saveDirectory() + "players/" + toHex(id.data(), id.size()) +
               text;
    }
};

} // namespace

NetPlayerInfo::Id D_PlayerId()
{
    static NetPlayerInfo::Id id{};
    static bool made = false;
    if (made)
        return id;
    made = true;
    const std::string kept = readText(idPath());
    std::uint8_t address[6];
    if (platform::system().hardwareAddress(address)) {
        // FNV-1a (64 bits) over this port's own words and the address: the
        // same every time, and nothing else's ID (nor the address) from it.
        std::uint64_t h = 14695981039346656037ull;
        auto add = [&h](std::uint8_t b) { h = (h ^ b) * 1099511628211ull; };
        for (const char* c = "doom-psp player id 1"; *c; ++c)
            add(static_cast<std::uint8_t>(*c));
        for (std::uint8_t b : address)
            add(b);
        for (std::size_t i = 0; i < id.size(); ++i)
            id[i] = static_cast<std::uint8_t>(h >> (8 * i));
    } else if (!fromHex(kept, id)) {
        // No hardware address (the host build): random, made once.
        std::random_device random;
        for (auto& b : id)
            b = static_cast<std::uint8_t>(random());
    }
    const std::string text = toHex(id.data(), id.size());
    if (kept.compare(0, text.size(), text) != 0)
        M_WriteFile(idPath().c_str(), text.data(), static_cast<int>(text.size()));
    return id;
}

std::string D_PlayerIdText()
{
    const NetPlayerInfo::Id id = D_PlayerId();
    return toHex(id.data(), id.size());
}

std::string D_CleanName(const std::string& name, std::size_t length)
{
    std::string clean;
    for (char raw : name) {
        if (clean.size() >= length)
            break;
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        if (c != ' ' && (c < '!' || c > '_'))
            c = '?'; // (Doom's small font: ! to _)
        clean += c;
    }
    while (!clean.empty() && clean.back() == ' ')
        clean.pop_back();
    while (!clean.empty() && clean.front() == ' ')
        clean.erase(clean.begin());
    return clean;
}

std::string D_PlayerName()
{
    std::string name = D_CleanName(M_Settings().player_name);
    if (name.empty())
        name = D_CleanName(platform::system().ownerName());
    return name.empty() ? "PLAYER" : name;
}

NetIconStore& D_IconStore()
{
    static StickStore store;
    return store;
}

} // namespace engine
