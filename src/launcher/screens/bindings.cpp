// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: KEY BINDINGS: each button's action.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::turnBinding(int button, int direction) -> void
{
    const std::vector<Action> list = actions();
    int& key = M_EditSettings().pad_bindings[button];
    int at = static_cast<int>(list.size()) - 1;
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (list[static_cast<std::size_t>(i)].key == key)
            at = i;
    const int count = static_cast<int>(list.size());
    at = (at + direction + count) % count;
    key = list[static_cast<std::size_t>(at)].key;
}

auto Launcher::actionName(int key) -> const char*
{
    for (const Action& a : actions())
        if (a.key == key)
            return a.name;
    return "OTHER KEY";
}

// Screen::Bindings's buttons.
auto Launcher::handleBindings(const Input& in) -> const CatalogEntry*
{
    // PRESET (row 0: every button at once), then each button.
    const int rows = platform::kPadButtonCount + 1;
    binding_ = std::clamp(binding_ + in.upDown, 0, rows - 1);
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    const int button = binding_ - 1;
    if (binding_ == 0 && turn) {
        const int count = static_cast<int>(presets().size());
        const int at = presetOf(M_Settings().pad_bindings);
        const int next = at < 0 ? (turn > 0 ? 0 : count - 1) : (at + turn + count) % count;
        const auto& keys = presets()[static_cast<std::size_t>(next)].keys;
        std::copy(keys.begin(), keys.end(), std::begin(M_EditSettings().pad_bindings));
        sound("DSSTNMOV");
    } else if (button >= 0 && button != kFixedButton && turn) {
        turnBinding(button, turn);
    }
    if (in.back) {
        M_SaveDefaults();
        screen_ = fromHelp_ ? Screen::Help : Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
