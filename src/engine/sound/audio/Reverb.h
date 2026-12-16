// SPDX-License-Identifier: GPL-2.0-or-later
//
// A room's echo: the sound rings on for a moment after it stops, softly, from
// all around (a Sound Canvas adds it to General MIDI music; MIDI songs ask
// for it). Schroeder's and Moorer's design, as Freeverb has it: four comb
// filters (each a delay fed back on itself, darkened a little each time: a
// room swallows the highs first) side by side, then two all-pass filters in
// turn that smear their echoes into a wash; the right side's delays a few
// samples longer than the left's, for width. What comes out is added to what
// went in.
//
// Its settings (SETTINGS: SOUND): how loud the echo, how long it rings (the
// room's size), how bright. Off, it does nothing.
//
#pragma once

#include "sound/audio/AudioEffect.h"

#include <cstdint>

namespace engine::audio {

class Reverb final : public AudioEffect
{
public:
    static constexpr int kCombs = 4;
    static constexpr int kAllpasses = 2;

    Reverb() { setRate(44100); }

    // amount, room, brightness: 1..10 (amount 0: off).
    void set(int amount, int room, int brightness);
    bool on() const { return wet_ > 0.0f; }

    void setRate(int rate) override;
    void process(std::int32_t* frames, int count, bool input) override;

private:
    // Room for each delay at up to 48 kHz.
    static constexpr int kCombRoom = 1536;
    static constexpr int kAllpassRoom = 640;

    struct Comb
    {
        float buffer[kCombRoom];
        int length = 1;
        int at = 0;
        float store = 0.0f; // the darkening's state
    };
    struct Allpass
    {
        float buffer[kAllpassRoom];
        int length = 1;
        int at = 0;
    };

    void clear();

    Comb combs_[2][kCombs]{};
    Allpass allpasses_[2][kAllpasses]{};
    float feedback_ = 0.84f;
    float damp_ = 0.2f;
    float wet_ = 0.0f;
    int quiet_ = 0; // frames of silence in and out (then nothing to do)
};

} // namespace engine::audio
