// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS, the menu of the other screens.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::optionRows() -> const std::vector<OptionRow>&
{
    // (KEY BINDINGS: in SETTINGS' CONTROLS, as in the game.)
    static const std::vector<OptionRow> kRows{
        {"SETTINGS", Screen::Settings, ""},
        {"MULTIPLAYER", Screen::Player, ""},
        {"CUSTOMIZATION", Screen::Customize, ""},
        {"GET MODS", Screen::GetMods, "FROM THE INTERNET, YOUR COMPUTER OR PHONE"},
        {"MY GAMES", Screen::MyGames, "YOUR OWN: A GAME, ITS MAPS AND MODS, A NAME, A TAB"},
        {"CACHE", Screen::Cache, ""},
        {"GALLERY", Screen::Gallery, "YOUR SCREENSHOTS (THE SOUND BUTTON)"},
        {"UPDATE", Screen::Update, "A NEWER VERSION OF THE GAME, FROM GITHUB"},
        {"HELP", Screen::Help, ""}};
    return kRows;
}

// Screen::Options's buttons.
auto Launcher::handleOptions(const Input& in) -> const CatalogEntry*
{
    // The options menu (optionRows, drawn in screens/settings).
    option_ = std::clamp(option_ + in.upDown, 0, static_cast<int>(optionRows().size()) - 1);
    if (in.down(in.confirm) || in.down(platform::PadButton::Start)) {
        fromHelp_ = false;
        helpOpen_ = false;
        screen_ = optionRows()[static_cast<std::size_t>(option_)].screen;
        if (screen_ == Screen::GetMods)
            openGetMods();
        if (screen_ == Screen::Customize) {
            bots_.load();
            botRow_ = 0;
            deleteArmed_ = -1;
        }
        if (screen_ == Screen::MyGames) {
            myRow_ = 0;
            deleteArmed_ = -1;
        }
        if (screen_ == Screen::Gallery)
            openGallery();
        if (screen_ == Screen::Cache) {
            cacheRow_ = 0;
            cacheBytes_ = DC_TotalBytes();
        }
    } else if (in.back) {
        screen_ = Screen::List;
    }
    return nullptr;
}

} // namespace engine::launcher
