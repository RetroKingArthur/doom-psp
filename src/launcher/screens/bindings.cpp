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

} // namespace engine::launcher
