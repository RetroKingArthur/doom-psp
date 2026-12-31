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
        if (typeText("SERVER'S NAME", name, kMaxServerName))
            addServer_.name = D_CleanName(name, kMaxServerName);
        addNote_.clear();
        return;
    }
    if (addRow_ == 1) {
        std::string address = addServer_.address;
        if (typeText("ITS ADDRESS (AND :PORT IF NOT 2342)", address, 64,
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

auto Launcher::chosenServer() const -> const Server*
{
    return joinTab() == kTabList && net_.address >= 0 &&
                   net_.address < static_cast<int>(servers_.size())
               ? &servers_[static_cast<std::size_t>(net_.address)]
               : nullptr;
}

auto Launcher::putFirst(Server server) -> void
{
    servers_.putFirst(std::move(server));
    net_.address = 0;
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

auto Launcher::drawAddServer(const Look& look) -> void
{
    const int kLeft = (V_UiWidth() - 260) / 2, kRight = kLeft + 260;
    constexpr int kTop = 56, kBottom = 140;
    const std::uint8_t* dark = &look.colormap[28 * 256];
    V_UiRemap(kLeft + 1, kTop + 1, kRight - kLeft - 2, kBottom - kTop - 2, dark);
    V_UiFill(kLeft, kTop, kRight - kLeft, 1, look.whiteIndex);
    V_UiFill(kLeft, kBottom - 1, kRight - kLeft, 1, look.whiteIndex);
    V_UiFill(kLeft, kTop, 1, kBottom - kTop, look.whiteIndex);
    V_UiFill(kRight - 1, kTop, 1, kBottom - kTop, look.whiteIndex);
    const std::string title = "ADD A SERVER";
    drawText(look, (V_UiWidth() - textWidth(look, title)) / 2, kTop + 6, title, look.gold);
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
    drawText(look, (V_UiWidth() - textWidth(look, fit(look, note, 240))) / 2, kBottom - 14,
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
    drawText(look, (V_UiWidth() - textWidth(look, heading)) / 2, 6, heading, look.gold);
    if (servers_.empty()) {
        drawText(look, 28, kListTop, "NO SERVERS YET", look.white);
        drawText(look, 28, kListTop + kRowHeight,
                 button(PadGlyph::Triangle) + " ADDS ONE (A NAME, AN ADDRESS)", look.grey);
    }
    const int count = static_cast<int>(servers_.size());
    const int top = std::clamp(serverRow_ - visibleRows() + 2, 0, std::max(0, count - visibleRows()));
    for (int r = 0; r < visibleRows() && top + r < count; ++r) {
        const int i = top + r;
        const Server& server = servers_[static_cast<std::size_t>(i)];
        const int y = kListTop + r * kRowHeight;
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
