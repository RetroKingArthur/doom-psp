// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS, the menu of the other screens.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

// Screen::Options's buttons.
auto Launcher::handleOptions(const Input& in) -> const CatalogEntry*
{
    // The options menu (kOptions, screens/settings).
    option_ = std::clamp(option_ + in.upDown, 0, kOptionCount - 1);
    if (in.down(in.confirm) || in.down(platform::PadButton::Start)) {
        fromHelp_ = false;
        helpOpen_ = false;
        bindingsBack_ = Screen::Options;
        screen_ = option_ == 0   ? Screen::Bindings
                  : option_ == 1 ? Screen::Settings
                  : option_ == 2 ? Screen::Player
                  : option_ == 3 ? Screen::Customize
                  : option_ == 4 ? Screen::GetMods
                  : option_ == 5 ? Screen::Cache
                  : option_ == 6 ? Screen::Gallery
                                 : Screen::Help;
        if (screen_ == Screen::GetMods)
            openGetMods();
        if (screen_ == Screen::Customize) {
            bots_.load();
            botRow_ = 0;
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
