// SPDX-License-Identifier: GPL-2.0-or-later
//
// A stage the mixed sound goes through: interleaved stereo frames, 32-bit,
// changed in place. SoundMixer runs two chains of them: one on the sound
// effects made at 11 kHz or less (Lowpass), one on everything together,
// music included (Limiter, last). Another stage (a reverb, say) is one more
// class and one line in SoundMixer.
//
// process() runs on the PSP's Media Engine: no allocation, no C library.
//
#pragma once

#include <cstdint>

namespace engine::audio {

class AudioEffect
{
public:
    virtual ~AudioEffect() = default;
    // The output's rate (before the first process(), on the main CPU).
    virtual void setRate(int rate) = 0;
    // `frames` stereo frames; `input`: whether any are not silent (a stage
    // may skip a silent block once it has settled).
    virtual void process(std::int32_t* frames, int count, bool input) = 0;
};

} // namespace engine::audio
