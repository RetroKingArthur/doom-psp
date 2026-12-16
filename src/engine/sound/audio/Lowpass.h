// SPDX-License-Identifier: GPL-2.0-or-later
//
// A 4th-order Butterworth low-pass (two biquad sections, Q 0.541 and 1.307).
// For Doom's 11 kHz sound effects at 5 kHz: played at 44.1 kHz they leave
// images of themselves above their own band, heard as a fizz (a sound
// card's output filter took them away).
//
#pragma once

#include "sound/audio/AudioEffect.h"

namespace engine::audio {

class Lowpass final : public AudioEffect
{
public:
    explicit Lowpass(float cornerHz) : corner_(cornerHz) { setRate(44100); }

    void setRate(int rate) override;
    void process(std::int32_t* frames, int count, bool input) override;

private:
    // One section (transposed direct form II), per side.
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1[2] = {0.0f, 0.0f};
        float z2[2] = {0.0f, 0.0f};
    };
    float corner_;
    Biquad sections_[2];
};

} // namespace engine::audio
