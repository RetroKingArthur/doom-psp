// SPDX-License-Identifier: GPL-2.0-or-later
//
// Portable software mixer for Doom sound effects.
//
// Mixes up to kChannels 8-bit unsigned PCM voices (DMX lumps, typically
// 11025 Hz) into interleaved 16-bit stereo at the device rate, using the same
// volume/separation curves and pitch table as the original DOS/Linux code.
// An optional secondary source (music) is mixed on top.
//
// The sum is kept in 32 bits and goes through a limiter that looks ahead a
// little (two chunks of kChunkFrames), so several loud sounds and the music
// together turn down smoothly instead of clipping. Sounds of 11 kHz or less
// are low-passed first: played at 44.1 kHz they leave images of themselves
// above their own band, heard as a fizz (a sound card's output filter took
// them away).
//
// Thread model: render() runs on the audio thread; every other member is
// called from the game thread. Callers serialise them with platform::AudioLock.
//
#pragma once

#include "platform/Platform.h"

#include <array>
#include <cstdint>

namespace engine::audio {

struct SoundSample
{
    const std::uint8_t* data = nullptr; // unsigned 8-bit mono PCM
    std::uint32_t length = 0;           // in samples
    std::uint32_t rate = 11025;         // Hz
};

// 64-byte aligned (whole cache lines): the PSP's Media Engine may render it,
// and its state must not share a cache line with anything else.
class alignas(64) SoundMixer final : public platform::AudioSource
{
public:
    static constexpr int kChannels = 8;

    SoundMixer();

    void setOutputRate(int rate);

    // Returns a non-zero handle identifying the voice.
    int start(int soundId, const SoundSample& sample, int volume, int separation, int pitch);
    void stop(int handle);
    void stopAll();
    bool isPlaying(int handle) const;
    void update(int handle, int volume, int separation, int pitch);

    void setMusicSource(platform::AudioSource* music) { music_ = music; }

    void render(std::int16_t* out, std::size_t frames) override;

private:
    struct Voice
    {
        const std::uint8_t* data = nullptr; // nullptr: idle
        std::uint32_t length = 0;
        std::uint32_t rate = 0;
        std::uint32_t position = 0; // integer sample position
        std::uint32_t fraction = 0; // 16.16 fractional part
        std::uint32_t step = 0;     // 16.16 increment per output frame
        int leftVolume = 0;         // 0..127
        int rightVolume = 0;
        int soundId = -1;
        int handle = 0;
        unsigned age = 0;
    };

    // One section of the low-pass (transposed direct form II), per side.
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1[2] = {0.0f, 0.0f};
        float z2[2] = {0.0f, 0.0f};
    };

    static constexpr int kChunkFrames = 64;               // limiter step: 1.5 ms
    static constexpr int kDelayFrames = 2 * kChunkFrames; // its look-ahead
    static constexpr int kGainUnity = 1 << 16;            // gains in 16.16

    void setParams(Voice& v, int volume, int separation, int pitch) const;
    void designLowpass();
    // The voices' next `frames` into narrow_ (to be low-passed) and wide_;
    // whether a voice played into narrow_.
    bool mixVoices(int frames);
    void lowpass(int frames, bool input);
    void limit(std::int32_t left, std::int32_t right, std::int16_t* out);
    Voice* find(int handle);
    const Voice* find(int handle) const;

    std::array<Voice, kChannels> voices_{};
    platform::AudioSource* music_ = nullptr;

    std::array<Biquad, 2> lowpass_{}; // 4th order: two sections
    std::array<std::int32_t, kChunkFrames * 2> narrow_{};
    std::array<std::int32_t, kChunkFrames * 2> wide_{};
    std::array<std::int32_t, kDelayFrames * 2> delay_{};
    int delayPos_ = 0;
    int chunkCount_ = 0;
    int chunkPeak_ = 0;
    int gain_ = kGainUnity;          // applied to the frame leaving the delay
    int gainStep_ = 0;               // per frame, through the chunk going out
    int gainEnd_ = kGainUnity;       // where that ramp ends
    int waitingTarget_ = kGainUnity; // the gain the chunk going out next needs
    int outputRate_ = 44100;
    int nextHandle_ = 1;
    unsigned clock_ = 0;
};

} // namespace engine::audio
