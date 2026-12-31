// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Vita's buttons and left stick as the engine's pad (the PSP's layout:
// L and R its shoulders), and the system's keyboard for typing.
//
#pragma once

#include "../Platform.h"

namespace vita {

class VitaInput final : public platform::Input
{
public:
    void init() override;
    platform::PadState poll() override;
    platform::ConfirmButton confirmButton() const override { return confirm_; }
    bool editText(std::string_view title, std::string& text, std::size_t maxLength,
                  TextKind kind) override;
    void setDeadZone(float fraction) override { deadZone_ = fraction; }

private:
    platform::ConfirmButton confirm_ = platform::ConfirmButton::South;
    float deadZone_ = 0.2f;
};

} // namespace vita
