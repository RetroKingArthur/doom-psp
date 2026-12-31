// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaInput.h"

#include "Gxm.h"

#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/ime_dialog.h>
#include <psp2/system_param.h>

#include <cmath>
#include <vector>

namespace vita {

namespace {

using platform::PadButton;

struct ButtonMap
{
    unsigned native;
    PadButton pad;
};

// (The handheld's L and R are the triggers' bits; a PS TV's pad has L1 and
// R1 as well: both are the shoulders.)
constexpr ButtonMap kButtonMap[] = {
    {SCE_CTRL_UP, PadButton::Up},
    {SCE_CTRL_DOWN, PadButton::Down},
    {SCE_CTRL_LEFT, PadButton::Left},
    {SCE_CTRL_RIGHT, PadButton::Right},
    {SCE_CTRL_CROSS, PadButton::South},
    {SCE_CTRL_CIRCLE, PadButton::East},
    {SCE_CTRL_SQUARE, PadButton::West},
    {SCE_CTRL_TRIANGLE, PadButton::North},
    {SCE_CTRL_LTRIGGER, PadButton::LShoulder},
    {SCE_CTRL_RTRIGGER, PadButton::RShoulder},
    {SCE_CTRL_L1, PadButton::LShoulder},
    {SCE_CTRL_R1, PadButton::RShoulder},
    {SCE_CTRL_START, PadButton::Start},
    {SCE_CTRL_SELECT, PadButton::Select},
};

// A round dead zone, the rest of the stick's travel stretched to 0..1 (as
// the PSP's).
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

void VitaInput::init()
{
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    // The system's Enter button (Circle on Japanese consoles).
    int enter = SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS;
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &enter);
    confirm_ = enter == SCE_SYSTEM_PARAM_ENTER_BUTTON_CIRCLE ? platform::ConfirmButton::East
                                                             : platform::ConfirmButton::South;
}

platform::PadState VitaInput::poll()
{
    SceCtrlData data{};
    sceCtrlPeekBufferPositive(0, &data, 1);

    platform::PadState state;
    for (const auto& m : kButtonMap)
        if (data.buttons & m.native)
            state.buttons |= static_cast<std::uint32_t>(m.pad);

    // 0..255, 128 at rest.
    float x = (static_cast<int>(data.lx) - 128) / 127.0f;
    float y = (static_cast<int>(data.ly) - 128) / 127.0f;
    applyDeadZone(x, y, deadZone_);
    state.stickX = x;
    state.stickY = y;
    return state;
}

bool VitaInput::editText(std::string_view title, std::string& text, std::size_t maxLength,
                         TextKind kind)
{
    // The keyboard works in UTF-16; Doom's text is plain ASCII.
    std::vector<SceWChar16> titleText(title.begin(), title.end());
    titleText.push_back(0);
    std::vector<SceWChar16> initial(text.begin(), text.end());
    initial.push_back(0);
    std::vector<SceWChar16> out(maxLength + 1, 0);

    SceImeDialogParam param;
    sceImeDialogParamInit(&param);
    param.supportedLanguages = SCE_IME_LANGUAGE_ENGLISH;
    param.languagesForced = SCE_TRUE;
    // An address: the keys for a host name and a port (':' and '.').
    param.type = kind == TextKind::Address ? SCE_IME_TYPE_URL : SCE_IME_TYPE_BASIC_LATIN;
    param.option = 0;
    param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
    param.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_WITH_CLEAR;
    param.title = titleText.data();
    param.maxTextLength = static_cast<SceUInt32>(maxLength);
    param.initialText = initial.data();
    param.inputTextBuffer = out.data();
    if (sceImeDialogInit(&param) < 0)
        return false;

    Gxm::instance().runDialog(
        [] { return sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING; });

    SceImeDialogResult result{};
    sceImeDialogGetResult(&result);
    sceImeDialogTerm();
    if (result.button != SCE_IME_DIALOG_BUTTON_ENTER)
        return false;

    text.clear();
    for (std::size_t i = 0; i < out.size() && out[i] != 0; ++i) {
        const SceWChar16 c = out[i];
        // (What Doom's fonts can draw.)
        text.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : '?');
    }
    return true;
}

} // namespace vita
