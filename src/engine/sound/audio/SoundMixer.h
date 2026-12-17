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
// The sum is kept in 32 bits. Each sound goes to the band of its rate, and
// each band through its own chain of AudioEffect stages: a sound played
// faster than it was made leaves images of itself above its own band, heard
// as a fizz (a sound card's output filter took them away), so 11 kHz sounds
// (Doom's) are low-passed at 5 kHz, 22 kHz ones at 10 kHz, the others left
// as they are. Then everything, music included, goes through masterChain_
// (Limiter: several loud sounds and the music turned down smoothly instead
// of clipping). A band or a stage is added in the constructor.
//
// Thread model: render() runs on the audio thread; every other member is
// called before audio starts or by the AudioRenderer, which alone touches it
// once it runs (the game: AudioControl).
//
#pragma once

#include "platform/Platform.h"
#include "sound/audio/AudioEffect.h"
#include "sound/audio/Limiter.h"
#include "sound/audio/Lowpass.h"
#include "sound/audio/Reverb.h"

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

    // `handle` (non-zero, the caller's) names the voice from now on. False
    // if the sound has no samples.
    bool start(int handle, int soundId, const SoundSample& sample, int volume, int separation);
    void stop(int handle);
    void stopAll();
    bool isPlaying(int handle) const;
    // The handles playing, one a voice (0: none), kChannels of them.
    void handles(std::int32_t* out) const;
    void update(int handle, int volume, int separation);

    void setMusicSource(platform::AudioSource* music) { music_ = music; }

    // The reverb: 0 off, 1 on the music, 2 on everything (music and sound
    // effects); amount, room and brightness 1..10 (Reverb::set).
    void setReverb(int mode, int amount, int room, int brightness);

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
    // A band of sound rates: those up to maxRate (the first band that takes
    // them), mixed into bus and sent through chain.
    struct Band
    {
        std::uint32_t maxRate = 0;
        Chain chain;
        std::array<std::int32_t, kChunkFrames * 2> bus{};
        bool input = false; // a sound played into it this chunk
    };
    static constexpr int kBands = 3;

    // The voices' next `frames`, each into its band's bus.
    void mixVoices(int frames);
    Voice* find(int handle);
    const Voice* find(int handle) const;

    std::array<Voice, kChannels> voices_{};
    platform::AudioSource* music_ = nullptr;

    Lowpass lowpass11k_{5000.0f};  // an 11 kHz sound has nothing of its own above 5.5 kHz
    Lowpass lowpass22k_{10000.0f}; // a 22 kHz one, above 11 kHz
    Limiter limiter_;
    Reverb reverb_;
    int reverbMode_ = 0;
    std::array<std::int32_t, kChunkFrames * 2> music32_{}; // the music, for the reverb
    std::array<Band, kBands> bands_{};                     // 11 kHz, 22 kHz, the rest
    Chain masterChain_; // everything, the music too: the Limiter last
    int playing_ = 0;   // voices that played in the last block (the log)
    int outputRate_ = 44100;
    unsigned clock_ = 0;
};

} // namespace engine::audio
