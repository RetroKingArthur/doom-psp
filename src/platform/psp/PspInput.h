// SPDX-License-Identifier: GPL-2.0-or-later
//
// sceCtrl-based gamepad input plus the system on-screen keyboard (OSK) for
// text entry.
//
#pragma once

#include "../Platform.h"

namespace psp {

class PspInput final : public platform::Input
{
public:
    void init() override;
    platform::PadState poll() override;
    platform::ConfirmButton confirmButton() const override { return confirm_; }
    bool editText(std::string_view title, std::string& text, std::size_t maxLength,
                  TextKind kind) override;

    // Radial dead zone as a fraction of full deflection. PSP analog nubs
    // rarely rest at centre, so this is hardware calibration, not policy.
    void setDeadZone(float fraction) { deadZone_ = fraction; }

private:
    float deadZone_ = 0.22f;
    platform::ConfirmButton confirm_ = platform::ConfirmButton::South;
};

} // namespace psp
