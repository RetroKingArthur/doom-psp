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
        Preset classic{
            "CLASSIC", "SQUARE FIRES, CROSS USES, L AND R STRAFE", {}, defaults.joy_stick_mode};
        std::copy(std::begin(defaults.pad_bindings), std::end(defaults.pad_bindings),
                  classic.keys.begin());
        // Up, Down, Left, Right, Cross, Circle, Square, Triangle, L, R, Start, Select
        const Preset shooter{"SHOOTER",
                             "R FIRES, L USES, SQUARE AND CIRCLE STRAFE",
                             {KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW,
                              KEY_WEAPPREV, '.', ',', KEY_WEAPNEXT, ' ', KEY_RCTRL, KEY_ESCAPE,
                              KEY_TAB},
                             kStickMoveTurn};
        // The stick walks and strafes; Square and Circle turn (the d-pad's
        // left and right strafe, as the stick).
        const Preset stickMoves{"STICK MOVES",
                                "STICK WALKS AND STRAFES, SQUARE AND CIRCLE TURN, R FIRES",
                                {KEY_UPARROW, KEY_DOWNARROW, ',', '.', KEY_WEAPPREV, KEY_RIGHTARROW,
                                 KEY_LEFTARROW, KEY_WEAPNEXT, ' ', KEY_RCTRL, KEY_ESCAPE, KEY_TAB},
                                kStickMoveStrafe};
        return std::vector<Preset>{classic, shooter, stickMoves};
    }();
    return kPresets;
}

int presetOf()
{
    const Settings& s = M_Settings();
    const std::vector<Preset>& list = presets();
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        const Preset& p = list[static_cast<std::size_t>(i)];
        if (p.stick == s.joy_stick_mode &&
            std::equal(std::begin(s.pad_bindings), std::end(s.pad_bindings), p.keys.begin()))
            return i;
    }
    return -1;
}

void applyPreset(int preset)
{
    const Preset& p = presets()[static_cast<std::size_t>(preset)];
    std::copy(p.keys.begin(), p.keys.end(), std::begin(M_EditSettings().pad_bindings));
    M_EditSettings().joy_stick_mode = p.stick;
}

} // namespace engine::launcher
