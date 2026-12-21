// SPDX-License-Identifier: GPL-2.0-or-later
//
// Helpers for the PSP system utility dialogs (message box, OSK).
//
#pragma once

#include <psputility.h>

#include <cstddef>

namespace psp {

// Fills the common header every utility dialog needs, honouring the user's
// system language and confirm-button (Cross/Circle) preference.
void initDialogCommon(pspUtilityDialogCommon& common, std::size_t paramsSize);

// Shows a modal system message box. Blocks until dismissed.
void showMessageDialog(const char* message);
// The same with Yes and No: true for Yes.
bool askYesNoDialog(const char* question);

} // namespace psp
