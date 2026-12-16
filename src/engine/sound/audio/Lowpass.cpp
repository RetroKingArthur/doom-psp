// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/Lowpass.h"

#include <cmath>

namespace engine::audio {

void Lowpass::setRate(int rate)
{
    constexpr float kQ[2] = {0.54119610f, 1.30656296f};
    constexpr float kPi = 3.14159265f;
    const float w = 2.0f * kPi * corner_ / static_cast<float>(rate);
    const float cw = std::cos(w);
    for (int i = 0; i < 2; ++i) {
        const float alpha = std::sin(w) / (2.0f * kQ[i]);
        const float a0 = 1.0f + alpha;
        Biquad& bq = sections_[i];
        bq.b0 = (1.0f - cw) * 0.5f / a0;
        bq.b1 = (1.0f - cw) / a0;
        bq.b2 = bq.b0;
        bq.a1 = -2.0f * cw / a0;
        bq.a2 = (1.0f - alpha) / a0;
    }
}

void Lowpass::process(std::int32_t* frames, int count, bool input)
{
    // Filter state this small (a thousandth of a step) is let go, so a quiet
    // bus does not decay on into denormals, slow on any FPU.
    constexpr float kFlush = 0.001f;
    auto flush = [](float v) { return (v > -kFlush && v < kFlush) ? 0.0f : v; };
    for (Biquad& bq : sections_) {
        // Silent and settled: nothing to do (a section still ringing feeds
        // the next, which then runs too).
        if (!input && bq.z1[0] == 0.0f && bq.z1[1] == 0.0f && bq.z2[0] == 0.0f && bq.z2[1] == 0.0f)
            continue;
        input = true;
        for (int c = 0; c < 2; ++c) {
            float z1 = bq.z1[c];
            float z2 = bq.z2[c];
            for (int i = 0; i < count; ++i) {
                const auto x = static_cast<float>(frames[i * 2 + c]);
                const float y = bq.b0 * x + z1;
                z1 = bq.b1 * x - bq.a1 * y + z2;
                z2 = bq.b2 * x - bq.a2 * y;
                frames[i * 2 + c] = static_cast<std::int32_t>(y);
            }
            bq.z1[c] = flush(z1);
            bq.z2[c] = flush(z2);
        }
    }
}

} // namespace engine::audio
