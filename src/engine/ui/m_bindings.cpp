// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_bindings.h"

#include "core/doomdef.h"
#include "game/m_settings.h"
#include "render/v_buttons.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>

namespace engine {

namespace {

constexpr int kFixedButton = 10; // Start

// What a button can do in play: the key it sends (the game's own keys, as
// default.cfg has them).
struct Action
{
    const char* name;
    int key;
};

// KEY BINDINGS' presets: every button's key and the STICK at once.
// CLASSIC is the defaults; SHOOTER fires and uses on the shoulders, as the
// PSP's shooters do, strafing on Square and Circle; STICK MOVES walks and
// strafes on the stick, turning on Square and Circle.
struct Preset
{
    const char* name;
    const char* about;
    std::array<int, platform::kPadButtonCount> keys;
    int stick; // joy_stick_mode
};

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

// A button's next (1) or previous (-1) action, round (one that is none of
// these counts as the last).
void turnBinding(int button, int direction)
{
    if (button == kFixedButton)
        return;
    const std::vector<Action> list = actions();
    int& key = M_EditSettings().pad_bindings[button];
    const int count = static_cast<int>(list.size());
    int at = count - 1;
    for (int i = 0; i < count; ++i)
        if (list[static_cast<std::size_t>(i)].key == key)
            at = i;
    key = list[static_cast<std::size_t>((at + direction + count) % count)].key;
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
                                "STICK WALKS, SQUARE + CIRCLE TURN, R FIRES",
                                {KEY_UPARROW, KEY_DOWNARROW, ',', '.', KEY_WEAPPREV, KEY_RIGHTARROW,
                                 KEY_LEFTARROW, KEY_WEAPNEXT, ' ', KEY_RCTRL, KEY_ESCAPE, KEY_TAB},
                                kStickMoveStrafe};
        return std::vector<Preset>{classic, shooter, stickMoves};
    }();
    return kPresets;
}

// (-1: CUSTOM.)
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

const char* presetAbout()
{
    const int preset = presetOf();
    return preset < 0 ? "YOUR OWN: A PRESET REPLACES THEM ALL"
                      : presets()[static_cast<std::size_t>(preset)].about;
}

// The next (1) or previous (-1) preset, round; from CUSTOM the first or last.
void turnPreset(int direction)
{
    const int count = static_cast<int>(presets().size());
    const int at = presetOf();
    const int next = at < 0 ? (direction > 0 ? 0 : count - 1) : (at + direction + count) % count;
    const Preset& p = presets()[static_cast<std::size_t>(next)];
    std::copy(p.keys.begin(), p.keys.end(), std::begin(M_EditSettings().pad_bindings));
    M_EditSettings().joy_stick_mode = p.stick;
}

SettingRow describeButton(int button)
{
    SettingRow row{std::string(1, V_ButtonChar(V_PadButtonGlyph(button))) + " " +
                       kButtonNames[button],
                   M_PadActionName(M_Settings().pad_bindings[button]), "WHAT IT DOES IN PLAY"};
    if (button == kFixedButton) {
        row.fixed = true;
        row.note = "ALWAYS THE MENU";
    }
    return row;
}

constexpr int kPresetRow = 0, kStickRow = 1, kFirstButtonRow = 2;
constexpr int kWeaponSelectRow = kFirstButtonRow + platform::kPadButtonCount;

} // namespace

const char* M_PadActionName(int key)
{
    for (const Action& a : actions())
        if (a.key == key)
            return a.name;
    return "OTHER KEY";
}

const char* M_PadPresetName()
{
    const int preset = presetOf();
    return preset < 0 ? "CUSTOM" : presets()[static_cast<std::size_t>(preset)].name;
}

std::vector<SettingRow> M_DescribeBindingRows()
{
    std::vector<SettingRow> rows{{"PRESET", M_PadPresetName(), presetAbout()},
                                 {"STICK", M_StickName(M_Settings().joy_stick_mode),
                                  "WHAT ITS LEFT AND RIGHT DO: TURN OR STRAFE"}};
    for (int button = 0; button < platform::kPadButtonCount; ++button)
        rows.push_back(describeButton(button));
    // WEAPON SELECT: on a button, besides what it does (sys/i_input).
    const int holder = M_Settings().weapon_select_button;
    const bool on = holder >= 0 && holder < platform::kPadButtonCount;
    rows.push_back(
        {"WEAPON SELECT",
         on ? std::string(1, V_ButtonChar(V_PadButtonGlyph(holder))) + " HELD" : std::string("OFF"),
         "THAT BUTTON HELD: L AND R CHOOSE A WEAPON"});
    return rows;
}

void M_ChangeBindingRow(int row, int turn)
{
    int& stick = M_EditSettings().joy_stick_mode;
    if (row == kPresetRow)
        turnPreset(turn);
    else if (row == kStickRow)
        stick = (stick + turn + kStickChoices) % kStickChoices;
    else if (row < kWeaponSelectRow)
        turnBinding(row - kFirstButtonRow, turn);
    else {
        // OFF, then each button but START (the menu's), round.
        int& holder = M_EditSettings().weapon_select_button;
        do
            holder = (holder + 1 + turn + platform::kPadButtonCount + 1) %
                         (platform::kPadButtonCount + 1) -
                     1;
        while (holder == kFixedButton);
    }
}

} // namespace engine
