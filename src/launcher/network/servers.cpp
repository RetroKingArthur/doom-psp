// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: SERVERS: the saved servers (servers.txt), adding and editing one.
//
#include "launcher/launcher_class.h"
#include "launcher/network/multiplayer.h"

namespace engine::launcher {

auto Launcher::putFirst(Server server) -> void
{
    servers_.putFirst(std::move(server));
    multiplayer_->net_.address = 0;
}

auto Launcher::editServer(Server& server) -> bool
{
    std::string name = server.name;
    if (!typeText("SERVER'S NAME", name, kMaxServerName))
        return false;
    std::string address = server.address;
    if (!typeText("ITS ADDRESS (AND :PORT)", address, 64, platform::Input::TextKind::Address))
        return false;
    name = D_CleanName(name, kMaxServerName);
    address = trimmed(address);
    if (address.empty())
        return false;
    server.name = name.empty() ? D_CleanName(address, kMaxServerName) : name;
    server.address = address;
    return true;
}

auto Launcher::drawServers(const Look& look, const std::string& ok, const std::string& backKey)
    -> void
{
    if (servers_.empty()) {
        drawText(look, 28, listTop(), "NO SERVERS YET", look.white);
        drawText(look, 28, listTop() + kRowHeight,
                 button(PadGlyph::Triangle) + " ADDS ONE (A NAME, AN ADDRESS)", look.grey);
    }
    const int count = static_cast<int>(servers_.size());
    const int top =
        std::clamp(serverRow_ - visibleRows() + 2, 0, std::max(0, count - visibleRows()));
    for (int r = 0; r < visibleRows() && top + r < count; ++r) {
        const int i = top + r;
        const Server& server = servers_[static_cast<std::size_t>(i)];
        const int y = listTop() + r * kRowHeight;
        const bool selected = i == serverRow_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        const std::string address = fit(look, server.address, 130);
        const int addressX = V_UiWidth() - 12 - textWidth(look, address);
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
            servers_.save();
        }
        deleteArmed_ = -1;
    } else if (in.down(platform::PadButton::West) && count > 0) {
        if (deleteArmed_ == serverRow_) {
            servers_.erase(servers_.begin() + serverRow_);
            servers_.save();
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
