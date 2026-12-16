// SPDX-License-Identifier: GPL-2.0-or-later
//
// Portable software mixer for Doom sound effects.
//
// Mixes up to kChannels 8-bit unsigned PCM voices (DMX lumps, typically
// 11025 Hz) into interleaved 16-bit stereo at the device rate, using the same
// volume and separation curves as the original DOS/Linux code, each sound
// at its own pitch.
// An optional secondary source (music) is mixed on top.
//
// The sum is kept in 32 bits and goes through two chains of AudioEffect
// stages: the sounds of 11 kHz or less through narrowChain_ (Lowpass: their
// images above their band, a fizz), then everything, music included,
// through masterChain_ (Limiter: several loud sounds and the music turned
// down smoothly instead of clipping). A stage is added in the constructor.
//
// Thread model: render() runs on the audio thread; every other member is
// called from the game thread. Callers serialise them with platform::AudioLock.
//
#pragma once

#include "platform/Platform.h"
#include "sound/audio/AudioEffect.h"
#include "sound/audio/Limiter.h"
#include "sound/audio/Lowpass.h"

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
    int start(int soundId, const SoundSample& sample, int volume, int separation);
    void stop(int handle);
    void stopAll();
    bool isPlaying(int handle) const;
    void update(int handle, int volume, int separation);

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

    static constexpr int kChunkFrames = Limiter::kChunkFrames; // mixed at a time
    static constexpr int kMaxStages = 4;

    // A chain of stages, in order (fixed: the Media Engine allocates nothing).
    struct Chain
    {
        std::array<AudioEffect*, kMaxStages> stages{};
        int count = 0;
        void add(AudioEffect& stage) { stages[static_cast<std::size_t>(count++)] = &stage; }
        void setRate(int rate)
        {
            for (int i = 0; i < count; ++i)
                stages[static_cast<std::size_t>(i)]->setRate(rate);
        }
        void process(std::int32_t* frames, int n, bool input)
        {
            for (int i = 0; i < count; ++i)
                stages[static_cast<std::size_t>(i)]->process(frames, n, input);
        }
    };

    void setParams(Voice& v, int volume, int separation) const;
    // The voices' next `frames` into narrow_ (to be low-passed) and wide_;
    // whether a voice played into narrow_.
    bool mixVoices(int frames);
    Voice* find(int handle);
    const Voice* find(int handle) const;

    std::array<Voice, kChannels> voices_{};
    platform::AudioSource* music_ = nullptr;

    Lowpass lowpass_{5000.0f}; // (an 11 kHz sound has nothing of its own above 5.5 kHz)
    Limiter limiter_;
    Chain narrowChain_; // the sounds of 11 kHz or less
    Chain masterChain_; // everything, the music too: the Limiter last
    std::array<std::int32_t, kChunkFrames * 2> narrow_{};
    std::array<std::int32_t, kChunkFrames * 2> wide_{};
    int playing_ = 0; // voices that played in the last block (the log)
    int outputRate_ = 44100;
    int nextHandle_ = 1;
    unsigned clock_ = 0;
};

} // namespace engine::audio
