// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: KEY BINDINGS: each button's action, chosen from a list
// in the middle (Cross opens it on a row, Cross picks, back closes it).
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::bindingRows() -> std::vector<SettingRow>
{
    std::vector<SettingRow> rows = M_DescribeBindingRows();
    for (SettingRow& row : rows)
        row.listed = !row.fixed;
    return rows;
}

// Screen::Bindings's buttons.
auto Launcher::handleBindings(const Input& in) -> const CatalogEntry*
{
    if (bindingList_) {
        const int count = static_cast<int>(M_BindingChoices(binding_).names.size());
        bindingAt_ = std::clamp(bindingAt_ + in.upDown, 0, std::max(0, count - 1));
        if (in.down(in.confirm)) {
            M_ChooseBinding(binding_, bindingAt_);
            bindingList_ = false;
            sound("DSSTNMOV");
        } else if (in.back) {
            bindingList_ = false;
            sound("DSSWTCHN");
        }
        return nullptr;
    }
    const std::vector<SettingRow> rows = bindingRows();
    binding_ = std::clamp(binding_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    if (in.down(in.confirm) && !rows[static_cast<std::size_t>(binding_)].fixed) {
        const BindingChoices choices = M_BindingChoices(binding_);
        if (!choices.names.empty()) {
            bindingList_ = true;
            bindingAt_ = std::max(0, choices.current);
            sound("DSPISTOL");
        }
    } else if (in.back) {
        M_SaveDefaults();
        screen_ = bindingsBack_;
    }
    return nullptr;
}

} // namespace engine::launcher
