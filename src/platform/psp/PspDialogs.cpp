// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspDialogs.h"

#include "GuContext.h"

#include <cstring>

namespace psp {

void initDialogCommon(pspUtilityDialogCommon& common, std::size_t paramsSize)
{
    std::memset(&common, 0, sizeof(common));
    common.size = static_cast<unsigned>(paramsSize);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &common.language);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &common.buttonSwap);
    // Thread priorities used by the utility module while the dialog runs.
    common.graphicsThread = 0x11;
    common.accessThread = 0x13;
    common.fontThread = 0x12;
    common.soundThread = 0x10;
}

void showMessageDialog(const char* message)
{
    pspUtilityMsgDialogParams params{};
    initDialogCommon(params.base, sizeof(params));
    params.mode = PSP_UTILITY_MSGDIALOG_MODE_TEXT;
    params.options = PSP_UTILITY_MSGDIALOG_OPTION_TEXT;
    std::strncpy(params.message, message, sizeof(params.message) - 1);

    if (sceUtilityMsgDialogInitStart(&params) < 0)
        return;

    GuContext::instance().runModal([] {
        switch (sceUtilityMsgDialogGetStatus()) {
        case PSP_UTILITY_DIALOG_VISIBLE:
            sceUtilityMsgDialogUpdate(1);
            break;
        case PSP_UTILITY_DIALOG_QUIT:
            sceUtilityMsgDialogShutdownStart();
            break;
        case PSP_UTILITY_DIALOG_NONE:
            return false;
        default:
            break;
        }
        return true;
    });
}

} // namespace psp
