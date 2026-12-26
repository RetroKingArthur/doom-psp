// SPDX-License-Identifier: GPL-2.0-or-later
#include "sys/i_input.h"
#include "core/per_game.h"

#include "core/d_event.h"
#include "game/d_main.h"
#include "core/doomdef.h"
#include "core/doomstat.h"
#include "ui/m_menu.h"
#include "game/g_session.h"
#include "game/m_settings.h"
#include "sys/i_system.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace engine {


using platform::PadButton;
using platform::PadState;

namespace {

constexpr int bitIndex(PadButton b)
{
    int i = 0;
    for (auto v = static_cast<std::uint32_t>(b); v > 1; v >>= 1)
        ++i;
    return i;
}

// Menu auto-repeat timing, in input polls (one poll per game tic, 35 Hz).
constexpr int kRepeatDelay = 9;
constexpr int kRepeatInterval = 3;

// Joystick axis scale sent in ev_joystick events.
constexpr int kAxisMax = 32767;

enum class Context
{
    Menu,
    Game
};

struct ButtonState
{
    int keyDown = 0;      // key code currently held down for this button, 0 if none
    int heldTics = 0;     // for menu auto-repeat
    bool latched = false; // held across a context switch: inert until released
    // In a network game SELECT waits to see whether it is tapped (its own
    // key, on release) or held (the quick chat).
    std::uint64_t pressedAt = 0;
    bool waiting = false;
    int tapUp = 0; // a tap's key, let go at the next poll (WEAPON SELECT's button)
};

// SELECT held this long in a network game opens the quick chat.
constexpr std::uint64_t kQuickChatHoldUs = 500000;

ButtonState g_buttons[platform::kPadButtonCount];
Context g_lastContext = Context::Game;
int g_stickMenuKey = 0;
int g_stickHeldTics = 0;

void postKey(evtype_t type, int key)
{
    event_t ev{};
    ev.type = type;
    ev.data1 = key;
    D_PostEvent(&ev);
}

// Key sent by a button in menu context (0: none).
int menuKey(int index)
{
    switch (index) {
    case bitIndex(PadButton::Up):
        return KEY_UPARROW;
    case bitIndex(PadButton::Down):
        return KEY_DOWNARROW;
    case bitIndex(PadButton::Left):
        return KEY_LEFTARROW;
    case bitIndex(PadButton::Right):
        return KEY_RIGHTARROW;
    case bitIndex(PadButton::South):
    case bitIndex(PadButton::East): {
        // Confirm/back follow the system button assignment.
        const bool southConfirms =
            platform::input().confirmButton() == platform::ConfirmButton::South;
        const bool isSouth = index == bitIndex(PadButton::South);
        return isSouth == southConfirms ? KEY_ENTER : KEY_BACKSPACE;
    }
    case bitIndex(PadButton::North):
        return KEY_MENUNORTH;
    case bitIndex(PadButton::Start):
        return KEY_ESCAPE;
    case bitIndex(PadButton::LShoulder):
        return KEY_TABPREV;
    case bitIndex(PadButton::RShoulder):
        return KEY_TABNEXT;
    default:
        return 0;
    }
}

bool repeats(int key)
{
    return key == KEY_UPARROW || key == KEY_DOWNARROW || key == KEY_LEFTARROW ||
           key == KEY_RIGHTARROW;
}

void releaseAll()
{
    for (auto& b : g_buttons) {
        if (b.keyDown > 0)
            postKey(ev_keyup, b.keyDown);
        if (b.tapUp)
            postKey(ev_keyup, b.tapUp);
        b.keyDown = 0;
        b.heldTics = 0;
        b.tapUp = 0;
        b.waiting = false;
    }
    if (g_stickMenuKey)
        postKey(ev_keyup, g_stickMenuKey);
    g_stickMenuKey = 0;
    g_stickHeldTics = 0;

    event_t ev{};
    ev.type = ev_joystick;
    D_PostEvent(&ev);
}

// SELECT in a network game: a tap sends its key, a hold the quick chat.
// True if it handled the button.
bool handleSelect(int i, bool pressed, int key, Context ctx)
{
    ButtonState& b = g_buttons[i];
    if (i != bitIndex(PadButton::Select) || ctx != Context::Game || !G_Session().netgame ||
        (!b.waiting && b.keyDown))
        return false;
    const std::uint64_t now = platform::system().microseconds();
    if (pressed) {
        if (!b.waiting) {
            b.waiting = true;
            b.pressedAt = now;
        } else if (now - b.pressedAt >= kQuickChatHoldUs) {
            postKey(ev_keydown, KEY_QUICKCHAT);
            postKey(ev_keyup, KEY_QUICKCHAT);
            b.waiting = false;
            b.keyDown = -1; // held on: nothing more until released
        }
        return true;
    }
    if (b.waiting && key) {
        postKey(ev_keydown, key);
        postKey(ev_keyup, key);
    }
    b = ButtonState{};
    return true;
}

// KEY BINDINGS' WEAPON SELECT's button held this many polls (tics): not a
// tap, the weapons to choose from (about a third of a second).
constexpr int kWeaponSelectHold = 10;

// The key a button sends in play: its own; but L and R choose a weapon while
// WEAPON SELECT's button is held (not it, if it is L or R).
int gameKey(int index)
{
    const int key = M_Settings().pad_bindings[index];
    // WEAPON SELECT held: its PREVIOUS and NEXT buttons (L and R unless
    // changed) choose, their own keys not sent.
    const int holder = M_Settings().weapon_select_button;
    const int prev = M_Settings().weapon_select_prev;
    const int next = M_Settings().weapon_select_next;
    const bool picker = index == prev || index == next;
    if (!picker || index == holder || holder < 0 || holder >= platform::kPadButtonCount ||
        g_buttons[holder].keyDown != KEY_WEAPSELECT)
        return key;
    return index == prev ? KEY_WEAPPICKPREV : KEY_WEAPPICKNEXT;
}

// WEAPON SELECT's button in play: held past a tap, KEY_WEAPSELECT (until
// let go); let go before, a tap of its own key (down now, up at the next
// poll: what reads it held at a tic sees it). True if it handled the button.
bool handleWeaponSelect(int i, bool pressed, int key, Context ctx)
{
    ButtonState& b = g_buttons[i];
    if (ctx != Context::Game || i != M_Settings().weapon_select_button)
        return false;
    if (b.tapUp) {
        postKey(ev_keyup, b.tapUp);
        b.tapUp = 0;
    }
    if (pressed) {
        if (!b.keyDown && !b.waiting) {
            b.waiting = true;
            b.heldTics = 0;
        } else if (b.waiting && ++b.heldTics >= kWeaponSelectHold) {
            b.waiting = false;
            b.keyDown = KEY_WEAPSELECT;
            postKey(ev_keydown, KEY_WEAPSELECT);
        }
        return true;
    }
    if (b.waiting && key) {
        postKey(ev_keydown, key);
        b.tapUp = key;
    } else if (b.keyDown == KEY_WEAPSELECT) {
        postKey(ev_keyup, KEY_WEAPSELECT);
    }
    const int up = b.tapUp;
    b = ButtonState{};
    b.tapUp = up;
    return true;
}

void handleButtons(const PadState& pad, Context ctx)
{
    for (int i = 0; i < platform::kPadButtonCount; ++i) {
        const bool pressed = (pad.buttons >> i) & 1u;
        ButtonState& b = g_buttons[i];
        const int key = ctx == Context::Menu ? menuKey(i) : gameKey(i);
        if (handleSelect(i, pressed, key, ctx) || handleWeaponSelect(i, pressed, key, ctx))
            continue;
        if (b.keyDown < 0) {
            // The quick chat's hold: released at last.
            if (!pressed)
                b = ButtonState{};
            continue;
        }

        // Held on as its key changes (WEAPON SELECT pressed or let go with
        // it): the old one let go, the new pressed.
        if (pressed && b.keyDown > 0 && key != b.keyDown) {
            postKey(ev_keyup, b.keyDown);
            b = ButtonState{};
        }
        if (pressed && key) {
            if (!b.keyDown) {
                b.keyDown = key;
                b.heldTics = 0;
                postKey(ev_keydown, key);
            } else if (ctx == Context::Menu && repeats(key)) {
                ++b.heldTics;
                if (b.heldTics >= kRepeatDelay &&
                    (b.heldTics - kRepeatDelay) % kRepeatInterval == 0)
                    postKey(ev_keydown, key);
            }
        } else if (b.keyDown) {
            postKey(ev_keyup, b.keyDown);
            b = ButtonState{};
        }
    }
}

// In menus the analog stick behaves like the D-pad.
void handleMenuStick(const PadState& pad)
{
    int key = 0;
    if (std::fabs(pad.stickY) > 0.5f && std::fabs(pad.stickY) >= std::fabs(pad.stickX))
        key = pad.stickY < 0 ? KEY_UPARROW : KEY_DOWNARROW;
    else if (std::fabs(pad.stickX) > 0.5f)
        key = pad.stickX < 0 ? KEY_LEFTARROW : KEY_RIGHTARROW;

    if (key != g_stickMenuKey) {
        if (g_stickMenuKey)
            postKey(ev_keyup, g_stickMenuKey);
        g_stickMenuKey = key;
        g_stickHeldTics = 0;
        if (key)
            postKey(ev_keydown, key);
    } else if (key) {
        ++g_stickHeldTics;
        if (g_stickHeldTics >= kRepeatDelay &&
            (g_stickHeldTics - kRepeatDelay) % kRepeatInterval == 0)
            postKey(ev_keydown, key);
    }
}

void handleGameStick(const PadState& pad)
{
    event_t ev{};
    ev.type = ev_joystick;
    ev.data1 = 0;
    ev.data2 = static_cast<int>(pad.stickX * kAxisMax);
    ev.data3 = static_cast<int>(pad.stickY * kAxisMax);
    D_PostEvent(&ev);
}

} // namespace


namespace {

void applyControls()
{
    platform::input().setDeadZone(static_cast<float>(M_Settings().joy_dead_zone) / 100.0f);
    I_Printf("input: dead zone %d%%\n", M_Settings().joy_dead_zone);
}

} // namespace

void I_InitInput()
{
    // (The pad itself is initialised by the platform at boot.)
    applyControls();
    M_ListenSettings(SettingGroup::Controls, applyControls);
}

void I_PollInput()
{
    const PadState pad = platform::input().poll();
    const Context ctx = M_MenuActive() ? Context::Menu : Context::Game;

    // Buttons already held as the game starts (the one that picked it in
    // the launcher) wait to be released: not a press on the title screen.
    static bool started = false;
    PER_GAME(started);
    if (!started) {
        started = true;
        for (int i = 0; i < platform::kPadButtonCount; ++i)
            if ((pad.buttons >> i) & 1u)
                g_buttons[i].latched = true;
    }

    // Never leave keys held across a context switch: a button pressed to
    // open the menu must not keep the player firing afterwards.
    if (ctx != g_lastContext) {
        releaseAll();
        g_lastContext = ctx;
        // Swallow buttons still held until they are released.
        for (int i = 0; i < platform::kPadButtonCount; ++i) {
            if ((pad.buttons >> i) & 1u)
                g_buttons[i].latched = true;
        }
    }

    // Buttons latched by a context switch stay inert until released.
    PadState effective = pad;
    for (int i = 0; i < platform::kPadButtonCount; ++i) {
        if (!g_buttons[i].latched)
            continue;
        if ((pad.buttons >> i) & 1u)
            effective.buttons &= ~(1u << i);
        else
            g_buttons[i].latched = false;
    }

    handleButtons(effective, ctx);
    if (ctx == Context::Menu)
        handleMenuStick(pad);
    else
        handleGameStick(pad);
}

bool I_EditText(const char* title, char* buffer, int maxLength)
{
    std::string text(buffer);
    if (!platform::input().editText(title, text, static_cast<std::size_t>(maxLength)))
        return false;
    std::strncpy(buffer, text.c_str(), static_cast<std::size_t>(maxLength));
    buffer[maxLength] = '\0';
    return true;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_lastContext, g_stickMenuKey, g_stickHeldTics, g_buttons);

} // namespace engine
