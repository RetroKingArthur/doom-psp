// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: HELP: its topics.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::padButtonFor(int key) -> std::string
{
    for (int b = 0; b < platform::kPadButtonCount; ++b)
        if (M_Settings().pad_bindings[b] == key)
            return button(V_PadButtonGlyph(b));
    return {};
}

auto Launcher::drawHelp(const Look& look) -> void
{
    static const char* const kTopics[kHelpTopics] = {"QUICK CHAT", "CONTROLS", "SCREENSHOTS"};
    const std::string heading = helpOpen_ ? kTopics[help_] : "HELP";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    if (!helpOpen_) {
        static const char* const kAbout[kHelpTopics] = {"MESSAGES IN NETWORK GAMES: HOW, AND YOURS",
                                                        "WHAT EACH BUTTON DOES, AND THE PRESETS",
                                                        "PICTURES OF THE SCREEN: THE SOUND BUTTON"};
        for (int i = 0; i < kHelpTopics; ++i) {
            const int y = kListTop + i * kRowHeight;
            if (i == help_)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, kTopics[i], i == help_ ? look.white : nullptr);
        }
        drawFooter(
            look,
            {kAbout[help_], Tone::Grey, {{V_ConfirmButton(), "OPEN"}, {V_BackButton(), "BACK"}}});
        return;
    }
    std::vector<std::pair<std::string, const std::uint8_t*>> lines;
    if (help_ == kHelpQuickChat) {
        const std::string select = button(PadGlyph::Select);
        const std::string send = padButtonFor(M_Settings().key_use);
        const std::string name = D_PlayerName();
        lines = {
            {"IN A NETWORK GAME, HOLD " + select + ":", look.white},
            {"YOUR MESSAGES SHOW OVER THE GAME", look.grey},
            {button(PadGlyph::UpDown) + " CHOOSE ONE", look.grey},
            {(send.empty() ? std::string("USE") : send) + " SENDS IT (THE USE BUTTON)", look.grey},
            {button(PadGlyph::Start) + " CLOSES THE LIST", look.grey},
            {"A TAP OF " + select + " STILL OPENS THE AUTOMAP", look.grey},
            {"", nullptr},
            {"THE OTHERS SEE IT WITH YOUR NAME:", look.white},
            {(name.empty() ? std::string("YOU") : name) + ": I'M OK.", look.gold},
            {"", nullptr},
            {"TWO LISTS, CO-OP AND DEATHMATCH,", look.white},
            {std::to_string(kQuickChatMessages) + " MESSAGES EACH, YOURS TO WRITE", look.grey},
        };
    } else if (help_ == kHelpShots) {
        const bool works = platform::video().screenshotButton();
        lines = {
            {"THE SOUND BUTTON, UNDER THE SCREEN:", look.white},
            {"A SHORT PRESS: A SCREENSHOT", look.gold},
            {"HELD: THE SOUND MUTES, AS ALWAYS", look.grey},
            {"", nullptr},
            {"THE GAME DOES NOT STOP FOR IT,", look.grey},
            {"IN A GAME OR IN THE LAUNCHER", look.grey},
            {"", nullptr},
            {"IN THE PSP'S PHOTO: FOLDER DOOM", look.white},
            {"(PICTURE/DOOM): OPTIONS, GALLERY", look.grey},
            {"", nullptr},
            {"WITH HEADPHONES, A PRESS ALSO", look.grey},
            {"CHANGES THE SOUND MODE", look.grey},
            {works ? "THE BUTTON IS WATCHED" : "IT NEEDS ARK-4 OR PRO FIRMWARE",
             works ? look.gold : nullptr},
        };
    } else {
        lines.emplace_back("STICK  MOVE (UP, DOWN), TURN (LEFT, RIGHT)", look.white);
        // (The face buttons in every screen's order, then L, R, START,
        // SELECT; the d-pad as the stick.)
        std::vector<int> order;
        for (int b = 4; b < platform::kPadButtonCount; ++b)
            order.push_back(b);
        std::stable_sort(order.begin(), order.end(), [](int a, int b) {
            return V_HintRank(V_ButtonChar(V_PadButtonGlyph(a))) <
                   V_HintRank(V_ButtonChar(V_PadButtonGlyph(b)));
        });
        for (const int b : order)
            lines.emplace_back(button(V_PadButtonGlyph(b)) + "  " +
                                   M_PadActionName(M_Settings().pad_bindings[b]),
                               look.grey);
        lines.emplace_back(button(PadGlyph::Up) + button(PadGlyph::Down) + button(PadGlyph::Left) +
                               button(PadGlyph::Right) + "  AS THE STICK (MOVE, TURN)",
                           look.grey);
        const int preset = M_PadPresetOf();
        lines.emplace_back("", nullptr);
        lines.emplace_back(std::string("PRESET: ") +
                               (preset < 0 ? "CUSTOM (YOUR OWN)"
                                           : M_PadPresets()[static_cast<std::size_t>(preset)].name),
                           look.gold);
    }
    int y = kListTop;
    for (const auto& [text, colour] : lines) {
        if (!text.empty())
            drawText(look, 28, y, fit(look, text, SCREENWIDTH - 40), colour);
        y += kRowHeight;
    }
    drawFooter(look, {help_ == kHelpQuickChat  ? "SET IN OPTIONS: MULTIPLAYER: QUICK CHAT"
                      : help_ == kHelpControls ? "SET IN OPTIONS: KEY BINDINGS"
                                               : "",
                      Tone::Grey,
                      {{V_ConfirmButton(), help_ == kHelpQuickChat  ? "EDIT MESSAGES"
                                           : help_ == kHelpControls ? "CHANGE"
                                                                    : ""},
                       {V_BackButton(), "BACK"}}});
}

// Screen::Help's buttons.
auto Launcher::handleHelp(const Input& in) -> const CatalogEntry*
{
    // HELP: a topic (Cross opens it); in one, Cross goes to where
    // it is set up (its back comes here again).
    if (!helpOpen_) {
        help_ = std::clamp(help_ + in.upDown, 0, kHelpTopics - 1);
        if (in.down(in.confirm)) {
            helpOpen_ = true;
            sound("DSPISTOL");
        } else if (in.back) {
            screen_ = Screen::Options;
        }
    } else if (in.down(in.confirm) && help_ != kHelpShots) {
        fromHelp_ = true;
        if (help_ == kHelpQuickChat) {
            chatRow_ = 0;
            deleteArmed_ = -1;
            screen_ = Screen::QuickChat;
        } else if (help_ == kHelpControls) {
            binding_ = 0;
            screen_ = Screen::Bindings;
        }
    } else if (in.back) {
        helpOpen_ = false;
    }
    return nullptr;
}

} // namespace engine::launcher
