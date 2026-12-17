// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/SoundMixer.h"

#include "core/sounds.h"

#include <algorithm>

namespace engine::audio {

namespace {

// Sounds that cut themselves off instead of stacking (vanilla behaviour).
bool isSingleInstance(int id)
{
    return id == sfx_sawup || id == sfx_sawidl || id == sfx_sawful || id == sfx_sawhit ||
           id == sfx_stnmov || id == sfx_pistol;
}

inline std::int16_t clamp16(int v)
{
    return static_cast<std::int16_t>(std::clamp(v, -32768, 32767));
}

} // namespace

SoundMixer::SoundMixer()
{
    bands_[0].maxRate = 12000;
    bands_[0].chain.add(lowpass11k_);
    bands_[1].maxRate = 24000;
    bands_[1].chain.add(lowpass22k_);
    bands_[2].maxRate = 0xffffffffu; // (no stage: 44 kHz sounds have their highs)
    masterChain_.add(limiter_);
}

void SoundMixer::setParams(Voice& v, int volume, int separation) const
{
    volume = std::clamp(volume, 0, 127);
    // Vanilla's quadratic panning law; separation 0 = left, 255 = right.
    int sep = std::clamp(separation, 0, 255) + 1;
    int left = volume - ((volume * sep * sep) >> 16);
    sep -= 257;
    int right = volume - ((volume * sep * sep) >> 16);
    v.leftVolume = std::clamp(left, 0, 127);
    v.rightVolume = std::clamp(right, 0, 127);

    // Each sound at its own rate (Doom's are 11025 Hz), stepped through in
    // 16.16 at the output's.
    v.step = static_cast<std::uint32_t>((static_cast<std::uint64_t>(v.rate) << 16) /
                                        static_cast<std::uint32_t>(outputRate_));
}

bool SoundMixer::start(int handle, int soundId, const SoundSample& sample, int volume,
                       int separation)
{
    if (!sample.data || sample.length == 0 || handle == 0)
        return false;

    Voice* slot = nullptr;
    if (isSingleInstance(soundId)) {
        for (auto& v : voices_) {
            if (v.data && v.soundId == soundId) {
                slot = &v;
                break;
            }
        }
    }
    if (!slot) {
        // Prefer a free voice, otherwise steal the oldest.
        for (auto& v : voices_) {
            if (!v.data) {
                slot = &v;
                break;
            }
        }
    }
    if (!slot) {
        slot = &*std::min_element(voices_.begin(), voices_.end(),
                                  [](const Voice& a, const Voice& b) { return a.age < b.age; });
    }

    Voice& v = *slot;
    v.data = sample.data;
    v.length = sample.length;
    v.rate = sample.rate;
    v.position = 0;
    v.fraction = 0;
    v.soundId = soundId;
    v.age = ++clock_;
    v.handle = handle;
    setParams(v, volume, separation);
    return true;
}

SoundMixer::Voice* SoundMixer::find(int handle)
{
    for (auto& v : voices_) {
        if (v.data && v.handle == handle)
            return &v;
    }
    return nullptr;
}

const SoundMixer::Voice* SoundMixer::find(int handle) const
{
    return const_cast<SoundMixer*>(this)->find(handle);
}

void SoundMixer::stop(int handle)
{
    if (Voice* v = find(handle))
        v->data = nullptr;
}

void SoundMixer::stopAll()
{
    for (Voice& v : voices_)
        v.data = nullptr;
}

bool SoundMixer::isPlaying(int handle) const
{
    return find(handle) != nullptr;
}

void SoundMixer::handles(std::int32_t* out) const
{
    for (std::size_t i = 0; i < voices_.size(); ++i)
        out[i] = voices_[i].data ? voices_[i].handle : 0;
}

void SoundMixer::update(int handle, int volume, int separation)
{
    if (Voice* v = find(handle))
        setParams(*v, volume, separation);
}

void SoundMixer::setOutputRate(int rate)
{
    outputRate_ = rate;
    for (Band& band : bands_)
        band.chain.setRate(rate);
    masterChain_.setRate(rate);
    reverb_.setRate(rate);
}

void SoundMixer::setReverb(int mode, int amount, int room, int brightness)
{
    reverbMode_ = mode;
    reverb_.set(mode ? amount : 0, room, brightness);
}

void SoundMixer::mixVoices(int frames)
{
    for (Band& band : bands_) {
        std::fill(band.bus.begin(), band.bus.end(), 0);
        band.input = false;
    }
    for (auto& v : voices_) {
        if (!v.data)
            continue;
        Band* band = &bands_[0];
        while (v.rate > band->maxRate)
            ++band;
        band->input = true;
        std::int32_t* o = band->bus.data();
        // A full-volume sound peaks at half the 16-bit range (128 * 127):
        // the room left is for the others and the music; the limiter takes
        // care of the rest.
        const int lv = v.leftVolume;
        const int rv = v.rightVolume;
        for (int i = 0; i < frames; ++i) {
            // Linear interpolation between the 11 kHz samples: repeating
            // each one (as before) adds harsh images above the sound.
            const int a = v.data[v.position];
            const int b = v.position + 1 < v.length ? v.data[v.position + 1] : a;
            const int s = a + (((b - a) * static_cast<int>(v.fraction)) >> 16) - 128;
            o[0] += s * lv;
            o[1] += s * rv;
            o += 2;

            v.fraction += v.step;
            v.position += v.fraction >> 16;
            v.fraction &= 0xffff;
            if (v.position >= v.length) {
                v.data = nullptr;
                break;
            }
        }
    }
}

void SoundMixer::render(std::int16_t* out, std::size_t frames)
{
    platform::traceAudio(platform::kTraceStep, platform::kStepMixStart);
    if (music_)
        music_->render(out, frames);
    else
        std::fill(out, out + frames * 2, std::int16_t{0});

    platform::traceAudio(platform::kTraceStep, platform::kStepVoices);
    playing_ = 0;
    for (const Voice& v : voices_)
        playing_ += v.data ? 1 : 0;
    platform::traceAudio(platform::kTraceSounds, static_cast<std::uint32_t>(playing_));
    for (std::size_t done = 0; done < frames; done += kChunkFrames) {
        const int n = static_cast<int>(std::min<std::size_t>(kChunkFrames, frames - done));
        mixVoices(n);
        for (Band& band : bands_)
            band.chain.process(band.bus.data(), n, band.input);
        // Everything together (the music in out), through the master chain;
        // the reverb on the music alone first, or on all of it.
        std::int16_t* o = out + done * 2;
        std::int32_t* bus = bands_[kBands - 1].bus.data();
        const bool musicReverb = reverbMode_ == 1 && reverb_.on();
        if (musicReverb) {
            for (int i = 0; i < n * 2; ++i)
                music32_[static_cast<std::size_t>(i)] = o[i];
            reverb_.process(music32_.data(), n, true);
        }
        for (int i = 0; i < n * 2; ++i) {
            for (int b = 0; b + 1 < kBands; ++b)
                bus[i] += bands_[static_cast<std::size_t>(b)].bus[static_cast<std::size_t>(i)];
            bus[i] += musicReverb ? music32_[static_cast<std::size_t>(i)] : o[i];
        }
        if (reverbMode_ == 2)
            reverb_.process(bus, n, true);
        masterChain_.process(bus, n, true);
        for (int i = 0; i < n * 2; ++i)
            o[i] = clamp16(static_cast<int>(bus[i]));
    }
    platform::traceAudio(platform::kTraceStep, platform::kStepMixDone);
}

} // namespace engine::audio
