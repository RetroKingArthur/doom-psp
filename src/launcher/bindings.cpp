// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/bindings.h"

#include "core/doomdef.h"
#include "game/m_settings.h"

#include <algorithm>
#include <iterator>

namespace engine::launcher {

std::vector<Action> actions()
{
    const Settings& s = M_Settings();
    return {{"MOVE FORWARD", s.key_up},
            {"MOVE BACK", s.key_down},
            {"TURN LEFT", s.key_left},
            {"TURN RIGHT", s.key_right},
            {"STRAFE LEFT", s.key_strafeleft},
            {"STRAFE RIGHT", s.key_straferight},
            {"FIRE", s.key_fire},
            {"USE", s.key_use},
            {"RUN", s.key_speed},
            {"STRAFE (HOLD)", s.key_strafe},
            {"NEXT WEAPON", KEY_WEAPNEXT},
            {"PREVIOUS WEAPON", KEY_WEAPPREV},
            {"AUTOMAP", KEY_TAB},
            {"MENU", KEY_ESCAPE},
            {"NOTHING", 0}};
}

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> kPresets = [] {
        const Settings defaults;
        Preset classic{"CLASSIC", "SQUARE FIRES, CROSS USES, L AND R STRAFE", {}};
        std::copy(std::begin(defaults.pad_bindings), std::end(defaults.pad_bindings),
                  classic.keys.begin());
        // Up, Down, Left, Right, Cross, Circle, Square, Triangle, L, R, Start, Select
        const Preset shooter{"SHOOTER",
                             "R FIRES, L USES, SQUARE AND CIRCLE STRAFE",
                             {KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW,
                              KEY_WEAPPREV, '.', ',', KEY_WEAPNEXT, ' ', KEY_RCTRL, KEY_ESCAPE,
                              KEY_TAB}};
        return std::vector<Preset>{classic, shooter};
    }();
    return kPresets;
}

int presetOf(const int (&bindings)[platform::kPadButtonCount])
{
    const std::vector<Preset>& list = presets();
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (std::equal(std::begin(bindings), std::end(bindings),
                       list[static_cast<std::size_t>(i)].keys.begin()))
            return i;
    return -1;
}

} // namespace engine::launcher
