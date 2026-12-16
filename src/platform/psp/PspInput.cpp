// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspInput.h"

#include "GuContext.h"
#include "PspDialogs.h"
#include "PspShots.h"

#include <pspctrl.h>
#include <psputility.h>

#include <cmath>
#include <vector>

namespace psp {

namespace {

using platform::PadButton;

struct ButtonMap
{
    unsigned native;
    PadButton pad;
};

constexpr ButtonMap kButtonMap[] = {
    {PSP_CTRL_UP, PadButton::Up},
    {PSP_CTRL_DOWN, PadButton::Down},
    {PSP_CTRL_LEFT, PadButton::Left},
    {PSP_CTRL_RIGHT, PadButton::Right},
    {PSP_CTRL_CROSS, PadButton::South},
    {PSP_CTRL_CIRCLE, PadButton::East},
    {PSP_CTRL_SQUARE, PadButton::West},
    {PSP_CTRL_TRIANGLE, PadButton::North},
    {PSP_CTRL_LTRIGGER, PadButton::LShoulder},
    {PSP_CTRL_RTRIGGER, PadButton::RShoulder},
    {PSP_CTRL_START, PadButton::Start},
    {PSP_CTRL_SELECT, PadButton::Select},
};

// Applies a radial dead zone and rescales the remaining range to 0..1 so
// small deflections still give fine control.
void applyDeadZone(float& x, float& y, float deadZone)
{
    const float mag = std::sqrt(x * x + y * y);
    if (mag <= deadZone) {
        x = y = 0.0f;
        return;
    }
    const float clamped = mag > 1.0f ? 1.0f : mag;
    const float scale = (clamped - deadZone) / (1.0f - deadZone) / mag;
    x *= scale;
    y *= scale;
}

} // namespace

void PspInput::init()
{
    sceCtrlSetSamplingCycle(0); // sample at vblank rate
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    // Honour the system "Enter button" assignment (Circle on Japanese units).
    int swap = PSP_UTILITY_ACCEPT_CROSS;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &swap);
    confirm_ = swap == PSP_UTILITY_ACCEPT_CIRCLE ? platform::ConfirmButton::East
                                                 : platform::ConfirmButton::South;
}

platform::PadState PspInput::poll()
{
    SceCtrlData data{};
    sceCtrlPeekBufferPositive(&data, 1);
    if (shots::tapped()) // (the sound button: kernel mode's, seen apart)
        shots::request();

    platform::PadState state;
    for (const auto& m : kButtonMap) {
        if (data.Buttons & m.native)
            state.buttons |= static_cast<std::uint32_t>(m.pad);
    }

    // Lx/Ly are 0..255 with 128 at rest.
    float x = (static_cast<int>(data.Lx) - 128) / 127.0f;
    float y = (static_cast<int>(data.Ly) - 128) / 127.0f;
    applyDeadZone(x, y, deadZone_);
    state.stickX = x;
    state.stickY = y;
    return state;
}

bool PspInput::editText(std::string_view title, std::string& text, std::size_t maxLength,
                        TextKind kind)
{
    // The OSK works in UTF-16. Doom's text is plain ASCII.
    std::vector<unsigned short> desc(title.begin(), title.end());
    desc.push_back(0);
    std::vector<unsigned short> in(text.begin(), text.end());
    in.push_back(0);
    std::vector<unsigned short> out(maxLength + 1, 0);

    SceUtilityOskData data{};
    data.language = PSP_UTILITY_OSK_LANGUAGE_DEFAULT;
    data.lines = 1;
    data.unk_24 = 1;
    // An address: the number and symbol keys only ('.' and ':').
    data.inputtype = kind == TextKind::Address ? PSP_UTILITY_OSK_INPUTTYPE_LATIN_DIGIT |
                                                     PSP_UTILITY_OSK_INPUTTYPE_LATIN_SYMBOL
                                               : PSP_UTILITY_OSK_INPUTTYPE_ALL;
    data.desc = desc.data();
    data.intext = in.data();
    data.outtextlength = static_cast<int>(out.size());
    data.outtextlimit = static_cast<int>(maxLength);
    data.outtext = out.data();

    SceUtilityOskParams params{};
    initDialogCommon(params.base, sizeof(params));
    params.datacount = 1;
    params.data = &data;

    if (sceUtilityOskInitStart(&params) < 0)
        return false;

    GuContext::instance().runModal([] {
        switch (sceUtilityOskGetStatus()) {
        case PSP_UTILITY_DIALOG_VISIBLE:
            sceUtilityOskUpdate(1);
            break;
        case PSP_UTILITY_DIALOG_QUIT:
            sceUtilityOskShutdownStart();
            break;
        case PSP_UTILITY_DIALOG_NONE:
            return false;
        default:
            break;
        }
        return true;
    });

    if (data.result == PSP_UTILITY_OSK_RESULT_CANCELLED)
        return false;

    text.clear();
    for (std::size_t i = 0; i < out.size() && out[i] != 0; ++i) {
        const unsigned short c = out[i];
        // Restrict to the printable ASCII range Doom's fonts can render.
        text.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : '?');
    }
    return true;
}

} // namespace psp
