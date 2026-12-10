// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/model/arguments.h"

#include <algorithm>

namespace engine::launcher {

const BotProfile& botOf(const BotList& bots, int bot)
{
    static const BotProfile kNone{"BOT", 2, ""};
    return bot >= 1 && bot <= static_cast<int>(bots.size()) ? bots[static_cast<std::size_t>(bot - 1)]
                                                            : kNone;
}

int botSkill(const BotList& bots, int skill, int bot)
{
    return std::clamp(skill >= 0 ? skill : botOf(bots, bot).skill, 0, 4);
}

std::vector<std::string> makeBotArguments(const BotList& bots, int skill, int slot, int bot)
{
    std::vector<std::string> args{"-bot", std::to_string(slot + 1), botOf(bots, bot).name,
                                  std::to_string(botSkill(bots, skill, bot))};
    if (!botOf(bots, bot).icon.empty())
        args.push_back(botOf(bots, bot).icon);
    return args;
}

std::vector<std::string> makeStartArguments(const StartSetup& start, const CatalogEntry& e)
{
    std::vector<std::string> args;
    if (start.level > 0) {
        args.insert(args.end(), {"-skill", std::to_string(start.skill + 1), "-warp"});
        if (e.mode == commercial) {
            args.push_back(std::to_string(start.level));
        } else {
            args.push_back(std::to_string((start.level - 1) / 9 + 1));
            args.push_back(std::to_string((start.level - 1) % 9 + 1));
        }
    }
    if (start.god)
        args.emplace_back("-iddqd");
    if (start.arsenal)
        args.emplace_back("-idkfa");
    if (start.ammo)
        args.emplace_back("-infiniteammo");
    if (start.noclip)
        args.emplace_back("-idclip");
    return args;
}

std::vector<std::string> makeNetArguments(const NetSetup& net, const CatalogEntry& e,
                                          const std::string& setUpServer, const Server* chosen,
                                          const BotList& bots)
{
    std::vector<std::string> args;
    if (net.host && net.offline && setUpServer.empty()) {
        // OFFLINE: no network; the bots in their places (sys/i_net none,
        // bot/b_bot them).
        args.insert(args.end(), {"-skill", std::to_string(net.skill + 1), "-warp"});
        if (e.mode != commercial)
            args.push_back(std::to_string(net.episode));
        args.push_back(std::to_string(net.map));
        if (net.mode == 1)
            args.emplace_back("-deathmatch");
        else if (net.mode == 2)
            args.emplace_back("-altdeath");
        for (int slot = 1; slot < MAXPLAYERS && net.mode != 0; ++slot)
            if (net.bots[slot] != 0) {
                const auto bot = makeBotArguments(bots, net.botSkill, slot, net.bots[slot]);
                args.insert(args.end(), bot.begin(), bot.end());
            }
        return args;
    }
    if (!net.wifi)
        args.emplace_back("-local");
    if (!setUpServer.empty()) {
        // Joining an empty dedicated server as its controller: what
        // HOST A GAME would host, sent as the game's settings.
        args.insert(args.end(),
                    {"-connect", setUpServer, "-maxplayers", std::to_string(net.players),
                     "-skill", std::to_string(net.skill + 1), "-warp"});
        if (e.mode != commercial)
            args.push_back(std::to_string(net.episode));
        args.push_back(std::to_string(net.map));
        if (net.mode == 1)
            args.emplace_back("-deathmatch");
        else if (net.mode == 2)
            args.emplace_back("-altdeath");
        return args;
    }
    if (!net.host) {
        if (const Server* server = net.wifi ? chosen : nullptr) {
            args.emplace_back("-connect");
            args.push_back(server->address);
        } else {
            args.emplace_back("-join");
        }
        return args;
    }
    args.insert(args.end(), {"-host", std::to_string(net.players)});
    // (LIST ON THE INTERNET: registered with the master server, as
    // Chocolate Doom's public servers are; publishes the address.)
    if (net.wifi && net.listed)
        args.emplace_back("-public");
    if (net.save >= 0) {
        // A saved game continued (its own skill and level): sent to
        // the players as they join (sys/i_net).
        args.insert(args.end(), {"-loadgame", std::to_string(net.save)});
    } else {
        args.insert(args.end(), {"-skill", std::to_string(net.skill + 1), "-warp"});
        if (e.mode != commercial)
            args.push_back(std::to_string(net.episode));
        args.push_back(std::to_string(net.map));
    }
    if (net.mode == 1)
        args.emplace_back("-deathmatch");
    else if (net.mode == 2)
        args.emplace_back("-altdeath");
    // The bots, each joining as a player after the host (in the order
    // of their places); one place always left for a person.
    for (int slot = 1; slot < net.players - 1 && net.mode != 0; ++slot)
        if (net.bots[slot] != 0) {
            const auto bot = makeBotArguments(bots, net.botSkill, slot, net.bots[slot]);
            args.insert(args.end(), bot.begin(), bot.end());
        }
    return args;
}

} // namespace engine::launcher
