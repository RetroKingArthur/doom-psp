// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: KEY BINDINGS: each button's action.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

// Screen::Bindings's buttons.
auto Launcher::handleBindings(const Input& in) -> const CatalogEntry*
{
    // PRESET (row 0: every button and the stick at once), STICK (row 1),
    // then each button.
    const int rows = platform::kPadButtonCount + kBindingFirstButton;
    binding_ = std::clamp(binding_ + in.upDown, 0, rows - 1);
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    const int button = binding_ - kBindingFirstButton;
    if (binding_ == 0 && turn) {
        M_TurnPadPreset(turn);
        sound("DSSTNMOV");
    } else if (binding_ == kBindingStick && turn) {
        M_EditSettings().joy_stick_mode =
            (M_Settings().joy_stick_mode + turn + kStickChoices) % kStickChoices;
    } else if (button >= 0 && turn) {
        M_TurnPadBinding(button, turn);
    }
    if (in.back) {
        M_SaveDefaults();
        screen_ = fromHelp_ ? Screen::Help : Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
