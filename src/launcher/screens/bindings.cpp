// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: KEY BINDINGS: each button's action.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

// Screen::Bindings's buttons.
auto Launcher::handleBindings(const Input& in) -> const CatalogEntry*
{
    const std::vector<SettingRow> rows = M_DescribeBindingRows();
    binding_ = std::clamp(binding_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    if (turn && !rows[static_cast<std::size_t>(binding_)].fixed) {
        M_ChangeBindingRow(binding_, turn);
        sound("DSSTNMOV");
    }
    if (in.back) {
        M_SaveDefaults();
        screen_ = fromHelp_ ? Screen::Help : Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
