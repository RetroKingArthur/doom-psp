// SPDX-License-Identifier: GPL-2.0-or-later
//
// Portable software mixer for Doom sound effects.
//
// Mixes up to kChannels 8-bit unsigned PCM voices (DMX lumps, typically
// 11025 Hz) into interleaved 16-bit stereo at the device rate, using the same
// volume/separation curves and pitch table as the original DOS/Linux code.
// An optional secondary source (music) is mixed on top.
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

    void setOutputRate(int rate) { outputRate_ = rate; }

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

    void setParams(Voice& v, int volume, int separation, int pitch) const;
    Voice* find(int handle);
    const Voice* find(int handle) const;

    std::array<Voice, kChannels> voices_{};
    platform::AudioSource* music_ = nullptr;
    int outputRate_ = 44100;
    int nextHandle_ = 1;
    unsigned clock_ = 0;
};

} // namespace engine::audio
