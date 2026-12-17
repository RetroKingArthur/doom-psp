// SPDX-License-Identifier: GPL-2.0-or-later
//
// A limiter that looks a little ahead: what is louder than the ceiling is
// turned down smoothly, never cut off (clipping is heard as crunch). It
// delays the sound by two chunks of kChunkFrames (2.9 ms at 44.1 kHz), so
// the gain is already down when a loud onset leaves. The last stage: its
// output stays within 16 bits.
//
#pragma once

#include "sound/audio/AudioEffect.h"

#include <array>

namespace engine::audio {

class Limiter final : public AudioEffect
{
public:
    static constexpr int kCeiling = 30000;     // under full scale
    static constexpr int kChunkFrames = 64;    // a gain step: 1.5 ms
    static constexpr int kGainUnity = 1 << 16; // gains in 16.16

    void setRate(int /*rate*/) override {}
    void process(std::int32_t* frames, int count, bool input) override;

private:
    static constexpr int kDelayFrames = 2 * kChunkFrames;

    std::array<std::int32_t, kDelayFrames * 2> delay_{};
    int delayPos_ = 0;
    int chunkCount_ = 0;
    int chunkPeak_ = 0;
    int gain_ = kGainUnity;          // applied to the frame leaving the delay
    int gainStep_ = 0;               // per frame, through the chunk going out
    int gainEnd_ = kGainUnity;       // where that ramp ends
    int waitingTarget_ = kGainUnity; // the gain the chunk going out next needs
};

} // namespace engine::audio
