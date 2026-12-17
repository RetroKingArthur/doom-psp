// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/m_bindings.h"

#include "core/doomdef.h"
#include "game/m_settings.h"

#include <algorithm>
#include <iterator>

namespace engine {

std::vector<Action> M_PadActions()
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

const char* M_PadActionName(int key)
{
    for (const Action& a : M_PadActions())
        if (a.key == key)
            return a.name;
    return "OTHER KEY";
}

void M_TurnPadBinding(int button, int direction)
{
    if (button == kFixedButton)
        return;
    const std::vector<Action> list = M_PadActions();
    int& key = M_EditSettings().pad_bindings[button];
    const int count = static_cast<int>(list.size());
    int at = count - 1;
    for (int i = 0; i < count; ++i)
        if (list[static_cast<std::size_t>(i)].key == key)
            at = i;
    key = list[static_cast<std::size_t>((at + direction + count) % count)].key;
}

const std::vector<Preset>& M_PadPresets()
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
                                "STICK WALKS, SQUARE + CIRCLE TURN, R FIRES",
                                {KEY_UPARROW, KEY_DOWNARROW, ',', '.', KEY_WEAPPREV, KEY_RIGHTARROW,
                                 KEY_LEFTARROW, KEY_WEAPNEXT, ' ', KEY_RCTRL, KEY_ESCAPE, KEY_TAB},
                                kStickMoveStrafe};
        return std::vector<Preset>{classic, shooter, stickMoves};
    }();
    return kPresets;
}

int M_PadPresetOf()
{
    const Settings& s = M_Settings();
    const std::vector<Preset>& list = M_PadPresets();
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        const Preset& p = list[static_cast<std::size_t>(i)];
        if (p.stick == s.joy_stick_mode &&
            std::equal(std::begin(s.pad_bindings), std::end(s.pad_bindings), p.keys.begin()))
            return i;
    }
    return -1;
}

const char* M_PadPresetName()
{
    const int preset = M_PadPresetOf();
    return preset < 0 ? "CUSTOM" : M_PadPresets()[static_cast<std::size_t>(preset)].name;
}

const char* M_PadPresetAbout()
{
    const int preset = M_PadPresetOf();
    return preset < 0 ? "YOUR OWN: A PRESET REPLACES THEM ALL"
                      : M_PadPresets()[static_cast<std::size_t>(preset)].about;
}

void M_TurnPadPreset(int direction)
{
    const int count = static_cast<int>(M_PadPresets().size());
    const int at = M_PadPresetOf();
    const int next = at < 0 ? (direction > 0 ? 0 : count - 1) : (at + direction + count) % count;
    const Preset& p = M_PadPresets()[static_cast<std::size_t>(next)];
    std::copy(p.keys.begin(), p.keys.end(), std::begin(M_EditSettings().pad_bindings));
    M_EditSettings().joy_stick_mode = p.stick;
}

} // namespace engine
