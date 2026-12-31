// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/network/server_list.h"

#include "game/d_player.h"
#include "game/m_misc.h"
#include "launcher/games/install/installation.h"
#include "launcher/games/model/text.h"

#include <algorithm>

namespace engine::launcher {

ServerList ServerList::read()
{
    ServerList list;
    // (An older version's addresses.txt: made servers.txt by the
    // installation.)
    const std::string text = readSmallText(Installation::serversFile());
    std::size_t start = 0;
    while (start < text.size() && list.size() < kMaxServers) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = text.substr(start, end - start);
        const std::size_t tab = line.find('\t');
        Server server;
        server.address = trimmed(tab == std::string::npos ? line : line.substr(tab + 1));
        server.name =
            D_CleanName(tab == std::string::npos ? server.address : trimmed(line.substr(0, tab)),
                        kMaxServerName);
        if (!server.address.empty())
            list.push_back(server);
        start = end + 1;
    }
    return list;
}

void ServerList::save() const
{
    std::string text;
    for (const Server& server : *this)
        text += server.name + "\t" + server.address + "\n";
    const std::string path = Installation::serversFile();
    M_WriteFile(path.c_str(), text.data(), static_cast<int>(text.size()));
}

void ServerList::putFirst(Server server)
{
    erase(std::remove_if(begin(), end(),
                         [&](const Server& s) { return s.address == server.address; }),
          end());
    insert(begin(), server);
    if (size() > kMaxServers)
        resize(kMaxServers);
    save();
}

} // namespace engine::launcher
