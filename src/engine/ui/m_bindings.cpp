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
    auto glyph = [](int button) { return std::string(1, V_ButtonChar(V_PadButtonGlyph(button))); };
    const int prev = M_Settings().weapon_select_prev, next = M_Settings().weapon_select_next;
    rows.push_back(
        {"WEAPON SELECT", on ? glyph(holder) + " HELD" : std::string("OFF"),
         "THAT BUTTON HELD: " + glyph(prev) + " AND " + glyph(next) + " CHOOSE A WEAPON"});
    // Its two buttons, while it is on (any but START, the held one and each
    // other).
    if (on) {
        SettingRow previous{"PREVIOUS", glyph(prev), "WITH WEAPON SELECT HELD: THE WEAPON BEFORE"};
        previous.sub = true;
        SettingRow following{"NEXT", glyph(next), "WITH WEAPON SELECT HELD: THE WEAPON AFTER"};
        following.sub = true;
        rows.push_back(previous);
        rows.push_back(following);
    }
    return rows;
}

namespace {

// A row's choices: each one's name and the value it sets (a preset's
// index, a stick mode, a key, a button: -1 OFF), and the value it is now.
struct Choice
{
    std::string name;
    int value;
};

std::string buttonChoice(int button)
{
    return std::string(1, V_ButtonChar(V_PadButtonGlyph(button))) + " " + kButtonNames[button];
}

std::vector<Choice> choicesOf(int row, int& now)
{
    const Settings& set = M_Settings();
    std::vector<Choice> list;
    if (row == kPresetRow) {
        now = presetOf();
        for (int i = 0; i < static_cast<int>(presets().size()); ++i)
            list.push_back({presets()[static_cast<std::size_t>(i)].name, i});
    } else if (row == kStickRow) {
        now = set.joy_stick_mode;
        for (int mode = 0; mode < kStickChoices; ++mode)
            list.push_back({M_StickName(mode), mode});
    } else if (row < kWeaponSelectRow) {
        const int button = row - kFirstButtonRow;
        now = set.pad_bindings[button];
        if (button != kFixedButton)
            for (const Action& a : actions())
                list.push_back({a.name, a.key});
    } else if (row == kWeaponSelectRow) {
        // OFF, then each button but START and its two choosing ones.
        now = set.weapon_select_button;
        list.push_back({"OFF", -1});
        for (int button = 0; button < platform::kPadButtonCount; ++button)
            if (button != kFixedButton && button != set.weapon_select_prev &&
                button != set.weapon_select_next)
                list.push_back({buttonChoice(button), button});
    } else {
        // PREVIOUS or NEXT: each button but START, the held one and the other.
        const bool previous = row == kWeaponSelectRow + 1;
        now = previous ? set.weapon_select_prev : set.weapon_select_next;
        const int other = previous ? set.weapon_select_next : set.weapon_select_prev;
        for (int button = 0; button < platform::kPadButtonCount; ++button)
            if (button != kFixedButton && button != set.weapon_select_button && button != other)
                list.push_back({buttonChoice(button), button});
    }
    return list;
}

} // namespace

BindingChoices M_BindingChoices(int row)
{
    int now = 0;
    BindingChoices choices;
    for (const Choice& c : choicesOf(row, now)) {
        if (c.value == now && (row != kPresetRow || now >= 0))
            choices.current = static_cast<int>(choices.names.size());
        choices.names.push_back(c.name);
    }
    return choices;
}

void M_ChooseBinding(int row, int choice)
{
    int now = 0;
    const std::vector<Choice> list = choicesOf(row, now);
    if (choice < 0 || choice >= static_cast<int>(list.size()))
        return;
    const int value = list[static_cast<std::size_t>(choice)].value;
    Settings& set = M_EditSettings();
    if (row == kPresetRow) {
        const Preset& p = presets()[static_cast<std::size_t>(value)];
        std::copy(p.keys.begin(), p.keys.end(), std::begin(set.pad_bindings));
        set.joy_stick_mode = p.stick;
    } else if (row == kStickRow) {
        set.joy_stick_mode = value;
    } else if (row < kWeaponSelectRow) {
        set.pad_bindings[row - kFirstButtonRow] = value;
    } else if (row == kWeaponSelectRow) {
        set.weapon_select_button = value;
    } else if (row == kWeaponSelectRow + 1) {
        set.weapon_select_prev = value;
    } else {
        set.weapon_select_next = value;
    }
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
    else if (row > kWeaponSelectRow) {
        // WEAPON SELECT's PREVIOUS or NEXT: each button round but START, the
        // held one and the other of the two.
        Settings& set = M_EditSettings();
        int& picker = row == kWeaponSelectRow + 1 ? set.weapon_select_prev : set.weapon_select_next;
        const int other =
            row == kWeaponSelectRow + 1 ? set.weapon_select_next : set.weapon_select_prev;
        do
            picker = (picker + turn + platform::kPadButtonCount) % platform::kPadButtonCount;
        while (picker == kFixedButton || picker == set.weapon_select_button || picker == other);
    } else {
        // OFF, then each button but START (the menu's), round.
        int& holder = M_EditSettings().weapon_select_button;
        // (Not one of its two choosing buttons either.)
        const Settings& set = M_Settings();
        do
            holder = (holder + 1 + turn + platform::kPadButtonCount + 1) %
                         (platform::kPadButtonCount + 1) -
                     1;
        while (holder == kFixedButton || holder == set.weapon_select_prev ||
               holder == set.weapon_select_next);
    }
}

} // namespace engine
