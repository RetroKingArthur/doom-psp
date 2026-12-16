// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/Reverb.h"

#include <algorithm>

namespace engine::audio {

namespace {

// Freeverb's tunings (in samples at 44.1 kHz): the comb filters' delays,
// mutually prime so their echoes do not line up, the all-passes', and the
// right side's spread.
constexpr int kCombTuning[Reverb::kCombs] = {1116, 1188, 1277, 1356};
constexpr int kAllpassTuning[Reverb::kAllpasses] = {556, 441};
constexpr int kStereoSpread = 23;
constexpr float kAllpassFeedback = 0.5f;
// Four combs side by side: the input scaled so the sum stays where it was.
constexpr float kInputGain = 0.03f;
// A tiny constant added to the input: the feedback never decays into
// denormal numbers (slow on any FPU). Far under anything heard.
constexpr float kAntiDenormal = 1e-18f;
// How long after silence in and out the echo has died away: then it rests.
constexpr int kQuietFrames = 44100 * 4;

} // namespace

void Reverb::set(int amount, int room, int brightness)
{
    amount = std::clamp(amount, 0, 10);
    room = std::clamp(room, 1, 10);
    brightness = std::clamp(brightness, 1, 10);
    const bool wasOn = on();
    wet_ = static_cast<float>(amount) * 0.04f;                    // up to 0.4 of the dry level
    feedback_ = 0.70f + 0.028f * static_cast<float>(room);        // 0.728 (a room) .. 0.98 (a hall)
    damp_ = 0.05f + 0.045f * static_cast<float>(10 - brightness); // 0.05 (bright) .. 0.455
    if (on() && !wasOn)
        clear(); // (no echo of what played long ago)
}

void Reverb::setRate(int rate)
{
    const float scale = static_cast<float>(rate) / 44100.0f;
    for (int side = 0; side < 2; ++side) {
        const int spread = side * kStereoSpread;
        for (int i = 0; i < kCombs; ++i)
            combs_[side][i].length =
                std::clamp(static_cast<int>(static_cast<float>(kCombTuning[i] + spread) * scale), 1,
                           kCombRoom);
        for (int i = 0; i < kAllpasses; ++i)
            allpasses_[side][i].length =
                std::clamp(static_cast<int>(static_cast<float>(kAllpassTuning[i] + spread) * scale),
                           1, kAllpassRoom);
    }
    clear();
}

void Reverb::clear()
{
    for (auto& side : combs_)
        for (Comb& c : side) {
            std::fill(c.buffer, c.buffer + kCombRoom, 0.0f);
            c.at = 0;
            c.store = 0.0f;
        }
    for (auto& side : allpasses_)
        for (Allpass& a : side) {
            std::fill(a.buffer, a.buffer + kAllpassRoom, 0.0f);
            a.at = 0;
        }
    quiet_ = kQuietFrames;
}

void Reverb::process(std::int32_t* frames, int count, bool /*input*/)
{
    if (!on())
        return;
    // Silent in, and the echo died away: nothing to do until sound comes.
    bool silent = true;
    for (int i = 0; i < count * 2 && silent; ++i)
        silent = frames[i] == 0;
    if (silent && quiet_ >= kQuietFrames)
        return;
    quiet_ = silent ? quiet_ + count : 0;

    const float feedback = feedback_;
    const float damp = damp_;
    const float undamped = 1.0f - damp;
    for (int f = 0; f < count; ++f) {
        std::int32_t* io = frames + f * 2;
        // Both sides feed it (Freeverb's): a mono input, a stereo echo.
        const float in =
            (static_cast<float>(io[0]) + static_cast<float>(io[1])) * kInputGain + kAntiDenormal;
        for (int side = 0; side < 2; ++side) {
            float out = 0.0f;
            for (Comb& c : combs_[side]) {
                const float delayed = c.buffer[c.at];
                c.store = delayed * undamped + c.store * damp;
                c.buffer[c.at] = in + c.store * feedback;
                if (++c.at >= c.length)
                    c.at = 0;
                out += delayed;
            }
            for (Allpass& a : allpasses_[side]) {
                const float delayed = a.buffer[a.at];
                a.buffer[a.at] = out + delayed * kAllpassFeedback;
                if (++a.at >= a.length)
                    a.at = 0;
                out = delayed - out;
            }
            io[side] += static_cast<std::int32_t>(out * wet_ * (1.0f / kInputGain) * 0.25f);
        }
    }
}

} // namespace engine::audio
