// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: SERVERS: the saved servers (servers.txt), adding and editing one.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::addServer() -> void
{
    if (addRow_ == 0) {
        std::string name = addServer_.name;
        if (platform::input().editText("SERVER'S NAME", name, kMaxServerName))
            addServer_.name = D_CleanName(name, kMaxServerName);
        addNote_.clear();
        return;
    }
    if (addRow_ == 1) {
        std::string address = addServer_.address;
        if (platform::input().editText("ITS ADDRESS (AND :PORT IF NOT 2342)", address, 64,
                                       platform::Input::TextKind::Address))
            addServer_.address = trimmed(address);
        addNote_.clear();
        return;
    }
    if (addServer_.address.empty()) {
        addNote_ = "TYPE ITS ADDRESS FIRST";
        return;
    }
    Server server = addServer_;
    if (server.name.empty())
        server.name = D_CleanName(server.address, kMaxServerName);
    putFirst(server);
    netRow_ = 0;
    adding_ = false;
    sound("DSPISTOL");
}

auto Launcher::serversPath() -> std::string
{
    return Installation::serversFile();
}

auto Launcher::readSmallText(const std::string& path) -> std::string
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file || file->size() > (64 << 10))
        return {};
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    return file->readExact(text.data(), text.size()) ? text : std::string();
}

auto Launcher::trimmed(const std::string& text) -> std::string
{
    std::size_t a = 0, b = text.size();
    while (a < b && static_cast<unsigned char>(text[a]) <= ' ')
        ++a;
    while (b > a && static_cast<unsigned char>(text[b - 1]) <= ' ')
        --b;
    return text.substr(a, b - a);
}

auto Launcher::readServers() -> std::vector<Server>
{
    std::vector<Server> list;
    // (An older version's addresses.txt: made servers.txt by the
    // installation.)
    const std::string text = readSmallText(serversPath());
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

auto Launcher::writeServers() const -> void
{
    std::string text;
    for (const Server& server : servers_)
        text += server.name + "\t" + server.address + "\n";
    M_WriteFile(serversPath().c_str(), text.data(), static_cast<int>(text.size()));
}

auto Launcher::chosenServer() const -> const Server*
{
    return joinTab() == kTabList && net_.address >= 0 &&
                   net_.address < static_cast<int>(servers_.size())
               ? &servers_[static_cast<std::size_t>(net_.address)]
               : nullptr;
}

auto Launcher::putFirst(Server server) -> void
{
    servers_.erase(std::remove_if(servers_.begin(), servers_.end(),
                                  [&](const Server& s) { return s.address == server.address; }),
                   servers_.end());
    servers_.insert(servers_.begin(), server);
    if (servers_.size() > kMaxServers)
        servers_.resize(kMaxServers);
    writeServers();
    net_.address = 0;
}

auto Launcher::editServer(Server& server) -> bool
{
    std::string name = server.name;
    if (!platform::input().editText("SERVER'S NAME", name, kMaxServerName))
        return false;
    std::string address = server.address;
    if (!platform::input().editText("ITS ADDRESS (AND :PORT)", address, 64,
                                    platform::Input::TextKind::Address))
        return false;
    name = D_CleanName(name, kMaxServerName);
    address = trimmed(address);
    if (address.empty())
        return false;
    server.name = name.empty() ? D_CleanName(address, kMaxServerName) : name;
    server.address = address;
    return true;
}

auto Launcher::drawAddServer(const Look& look) -> void
{
    const int kLeft = (SCREENWIDTH - 260) / 2, kRight = kLeft + 260;
    constexpr int kTop = 56, kBottom = 140;
    const std::uint8_t* dark = &look.colormap[28 * 256];
    for (int y = kTop; y < kBottom; ++y)
        for (int x = kLeft; x < kRight; ++x) {
            std::uint8_t& p = screens[0][y * SCREENWIDTH + x];
            p = y == kTop || y == kBottom - 1 || x == kLeft || x == kRight - 1 ? look.whiteIndex
                                                                               : dark[p];
        }
    const std::string title = "ADD A SERVER";
    drawText(look, (SCREENWIDTH - textWidth(look, title)) / 2, kTop + 6, title, look.gold);
    const std::pair<const char*, std::string> rows[] = {
        {"NAME", addServer_.name},
        {"ADDRESS", addServer_.address},
    };
    int y = kTop + 22;
    for (int i = 0; i < 2; ++i, y += kRowHeight) {
        const bool selected = i == addRow_;
        if (selected)
            drawText(look, kLeft + 6, y, ">", look.white);
        drawText(look, kLeft + 16, y, rows[i].first, selected ? look.white : nullptr);
        // (typed: a pencil)
        const int right = kRight - 10 - 12;
        const std::string value = fit(look, rows[i].second.empty() ? "-" : rows[i].second,
                                      right - (kLeft + 16) - textWidth(look, rows[i].first) - 10);
        drawText(look, right - textWidth(look, value), y, value, selected ? look.white : look.grey);
        drawPencil(look, kRight - 10 - 9, y);
    }
    y += kRowHeight / 2;
    const bool selected = addRow_ == 2;
    if (selected)
        drawText(look, kLeft + 6, y, ">", look.white);
    drawText(look, kLeft + 16, y, "SAVE", selected ? look.gold : nullptr);
    const std::string note = !addNote_.empty()         ? addNote_
                             : addServer_.name.empty() ? "NO NAME: NAMED BY ITS ADDRESS"
                                                       : "";
    drawText(look, (SCREENWIDTH - textWidth(look, fit(look, note, 240))) / 2, kBottom - 14,
             fit(look, note, 240), addNote_.empty() ? look.grey : look.gold);
    drawFooter(look,
               {"",
                Tone::Grey,
                {{V_ConfirmButton(), addRow_ == 2 ? "SAVE" : "TYPE"}, {V_BackButton(), "CANCEL"}}});
}

auto Launcher::drawServers(const Look& look, const std::string& ok, const std::string& backKey)
    -> void
{
    const std::string heading = "SERVERS";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    if (servers_.empty()) {
        drawText(look, 28, kListTop, "NO SERVERS YET", look.white);
        drawText(look, 28, kListTop + kRowHeight,
                 button(PadGlyph::Triangle) + " ADDS ONE (A NAME, AN ADDRESS)", look.grey);
    }
    const int count = static_cast<int>(servers_.size());
    const int top = std::clamp(serverRow_ - kVisibleRows + 2, 0, std::max(0, count - kVisibleRows));
    for (int r = 0; r < kVisibleRows && top + r < count; ++r) {
        const int i = top + r;
        const Server& server = servers_[static_cast<std::size_t>(i)];
        const int y = kListTop + r * kRowHeight;
        const bool selected = i == serverRow_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        const std::string address = fit(look, server.address, 130);
        const int addressX = SCREENWIDTH - 12 - textWidth(look, address);
        drawText(look, addressX, y, address, look.grey);
        drawText(look, 28, y, fit(look, server.name, addressX - 8 - 28),
                 selected ? look.white : nullptr);
    }
    std::string note = "SAVED ON THE MEMORY STICK (SERVERS.TXT)";
    if (deleteArmed_ >= 0 && deleteArmed_ < count)
        note = button(PadGlyph::Square) + " AGAIN DELETES " +
               servers_[static_cast<std::size_t>(deleteArmed_)].name;
    drawFooter(look, {note,
                      deleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                      {{PadGlyph::Triangle, "ADD"},
                       {PadGlyph::Square, count ? "DELETE" : ""},
                       {V_ConfirmButton(), count ? "EDIT" : ""},
                       {V_BackButton(), "BACK"}}});
}

// Screen::Servers's buttons.
auto Launcher::handleServers(const Input& in) -> const CatalogEntry*
{
    // SERVERS: Triangle adds one, Cross edits, Square deletes
    // (pressed again: a slip is not a loss).
    const int count = static_cast<int>(servers_.size());
    const int before = serverRow_;
    serverRow_ = std::clamp(serverRow_ + in.upDown, 0, std::max(0, count - 1));
    if (serverRow_ != before)
        deleteArmed_ = -1;
    if (in.down(platform::PadButton::North)) {
        Server added;
        if (editServer(added)) {
            putFirst(added);
            serverRow_ = 0;
        }
        deleteArmed_ = -1;
    } else if (in.down(in.confirm) && count > 0) {
        Server& server = servers_[static_cast<std::size_t>(serverRow_)];
        Server edited = server;
        if (editServer(edited)) {
            server = edited;
            writeServers();
        }
        deleteArmed_ = -1;
    } else if (in.down(platform::PadButton::West) && count > 0) {
        if (deleteArmed_ == serverRow_) {
            servers_.erase(servers_.begin() + serverRow_);
            writeServers();
            serverRow_ =
                std::clamp(serverRow_, 0, std::max(0, static_cast<int>(servers_.size()) - 1));
            deleteArmed_ = -1;
            sound("DSPISTOL");
        } else {
            deleteArmed_ = serverRow_;
        }
    } else if (in.down(in.cancel)) {
        deleteArmed_ = -1;
        screen_ = Screen::Player;
    }
    return nullptr;
}

} // namespace engine::launcher
