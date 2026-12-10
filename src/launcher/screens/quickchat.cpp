// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: QUICK CHAT: the messages, edited.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::editMessage(std::string& message) -> bool
{
    std::string typed = message;
    if (!platform::input().editText("QUICK CHAT MESSAGE", typed, kQuickChatLength))
        return false;
    typed = D_CleanName(typed, kQuickChatLength);
    if (typed.empty())
        return false;
    message = typed;
    return true;
}

auto Launcher::drawQuickChat(const Look& look, const std::string& ok, const std::string& backKey)
    -> void
{
    const std::string heading = "QUICK CHAT";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    // The two lists as tabs, as the game list's.
    const char* const kLists[2] = {"CO-OP", "DEATHMATCH"};
    const int gap = 16;
    const int width = textWidth(look, kLists[0]) + gap + textWidth(look, kLists[1]);
    int x = (SCREENWIDTH - width) / 2;
    for (int l = 0; l < 2; ++l) {
        drawText(look, x, kTabsTop, kLists[l], l == chatList_ ? look.white : look.grey);
        if (l == chatList_)
            for (int ux = x; ux < x + textWidth(look, kLists[l]); ++ux)
                screens[0][(kTabsTop + 9) * SCREENWIDTH + ux] = look.whiteIndex;
        x += textWidth(look, kLists[l]) + gap;
    }
    const byte* pal = look.playpal.data();
    V_DrawButton(4, kTabsTop, V_ButtonChar(PadGlyph::L), pal, true);
    V_DrawButton(SCREENWIDTH - 4 - 13, kTabsTop, V_ButtonChar(PadGlyph::R), pal, true);

    const std::vector<std::string>& list = M_QuickChat(chatList_ == 1);
    const int count = static_cast<int>(list.size());
    if (list.empty())
        drawText(look, 28, kListTop, "NONE: " + button(PadGlyph::Triangle) + " ADDS ONE",
                 look.grey);
    for (int i = 0; i < count; ++i) {
        const int y = kListTop + i * kRowHeight;
        const bool selected = i == chatRow_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, fit(look, list[static_cast<std::size_t>(i)], SCREENWIDTH - 40),
                 selected ? look.white : nullptr);
    }
    std::string note = std::to_string(count) + " OF " + std::to_string(kQuickChatMessages) +
                       ", SHOWN IN " + kLists[chatList_] + " GAMES";
    if (deleteArmed_ >= 0 && deleteArmed_ < count)
        note = button(PadGlyph::Square) + " AGAIN DELETES IT";
    else if (count >= static_cast<int>(kQuickChatMessages))
        note = "FULL: " + std::to_string(kQuickChatMessages) + " AT MOST";
    drawFooter(look,
               {note,
                deleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                {{PadGlyph::Triangle, count < static_cast<int>(kQuickChatMessages) ? "ADD" : ""},
                 {PadGlyph::Square, count ? "DELETE" : ""},
                 {V_ConfirmButton(), count ? "EDIT" : ""},
                 {V_BackButton(), "BACK"}}});
}

// Screen::QuickChat's buttons.
auto Launcher::handleQuickChat(const Input& in) -> const CatalogEntry*
{
    // QUICK CHAT: L/R the list (CO-OP, DEATHMATCH); Triangle
    // adds, Cross edits, Square deletes (pressed again).
    std::vector<std::string>& list = M_QuickChat(chatList_ == 1);
    const int count = static_cast<int>(list.size());
    const int before = chatRow_;
    if (in.down(platform::PadButton::LShoulder) || in.down(platform::PadButton::RShoulder)) {
        chatList_ = 1 - chatList_;
        chatRow_ = 0;
        deleteArmed_ = -1;
    } else {
        chatRow_ = std::clamp(chatRow_ + in.upDown, 0, std::max(0, count - 1));
        if (chatRow_ != before)
            deleteArmed_ = -1;
        if (in.down(platform::PadButton::North)) {
            deleteArmed_ = -1;
            std::string message;
            if (count < static_cast<int>(kQuickChatMessages) && editMessage(message)) {
                list.push_back(message);
                chatRow_ = static_cast<int>(list.size()) - 1;
                M_SaveQuickChat();
            }
        } else if (in.down(in.confirm) && count > 0) {
            deleteArmed_ = -1;
            std::string message = list[static_cast<std::size_t>(chatRow_)];
            if (editMessage(message)) {
                list[static_cast<std::size_t>(chatRow_)] = message;
                M_SaveQuickChat();
            }
        } else if (in.down(platform::PadButton::West) && count > 0) {
            if (deleteArmed_ == chatRow_) {
                list.erase(list.begin() + chatRow_);
                M_SaveQuickChat();
                chatRow_ = std::clamp(chatRow_, 0, std::max(0, static_cast<int>(list.size()) - 1));
                deleteArmed_ = -1;
                sound("DSPISTOL");
            } else {
                deleteArmed_ = chatRow_;
            }
        } else if (in.down(in.cancel)) {
            deleteArmed_ = -1;
            screen_ = fromHelp_ ? Screen::Help : Screen::Player;
        }
    }
    return nullptr;
}

} // namespace engine::launcher
