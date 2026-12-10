// SPDX-License-Identifier: GPL-2.0-or-later
//
// KEY BINDINGS: what each of the PSP's buttons does in play, and the
// presets that set them all at once.
//
#pragma once

#include "platform/Platform.h"

#include <array>
#include <vector>

namespace engine::launcher {

// What a button can do in play: the key it sends (the game's own keys, as
// default.cfg has them).
struct Action
{
    const char* name;
    int key;
};

std::vector<Action> actions();

// The PSP's buttons, in PadButton order. Start stays the menu: the game's
// menu can always be reached.
constexpr const char* kButtonNames[platform::kPadButtonCount] = {
    "UP",     "DOWN",     "LEFT", "RIGHT", "CROSS", "CIRCLE",
    "SQUARE", "TRIANGLE", "L",    "R",     "START", "SELECT"};
constexpr int kFixedButton = 10; // Start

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
const std::vector<Preset>& presets();
// The preset the buttons and the stick are (-1: CUSTOM, your own).
int presetOf();
// Sets them as the preset has them.
void applyPreset(int preset);

} // namespace engine::launcher
