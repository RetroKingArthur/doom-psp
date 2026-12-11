// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/SoundMixer.h"

#include "core/sounds.h"

#include <algorithm>
#include <cmath>

namespace engine::audio {

namespace {

// 2^(i/64) in 16.16 for i in [-128, 127]: pitch 128 is unity.
struct PitchTable
{
    std::array<std::uint32_t, 256> step{};
    PitchTable()
    {
        for (int i = 0; i < 256; ++i)
            step[i] = static_cast<std::uint32_t>(std::pow(2.0, (i - 128) / 64.0) * 65536.0);
    }
};

const PitchTable& pitchTable()
{
    static const PitchTable table;
    return table;
}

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
    // The pitch table now, not at the first sound: start() runs under the
    // audio lock, and 256 double-precision pow() calls (software on the PSP)
    // held it for 20 ms, long enough for the Media Engine, waiting for the
    // lock, to miss its block.
    pitchTable();
}

void SoundMixer::setParams(Voice& v, int volume, int separation, int pitch) const
{
    volume = std::clamp(volume, 0, 127);
    // Vanilla's quadratic panning law; separation 0 = left, 255 = right.
    int sep = std::clamp(separation, 0, 255) + 1;
    int left = volume - ((volume * sep * sep) >> 16);
    sep -= 257;
    int right = volume - ((volume * sep * sep) >> 16);
    v.leftVolume = std::clamp(left, 0, 127);
    v.rightVolume = std::clamp(right, 0, 127);

    const std::uint64_t pitchStep = pitchTable().step[std::clamp(pitch, 0, 255)];
    v.step =
        static_cast<std::uint32_t>((pitchStep * v.rate) / static_cast<std::uint32_t>(outputRate_));
}

int SoundMixer::start(int soundId, const SoundSample& sample, int volume, int separation, int pitch)
{
    if (!sample.data || sample.length == 0)
        return 0;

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
    v.handle = nextHandle_++;
    if (nextHandle_ <= 0)
        nextHandle_ = 1;
    setParams(v, volume, separation, pitch);
    return v.handle;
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

void SoundMixer::update(int handle, int volume, int separation, int pitch)
{
    if (Voice* v = find(handle))
        setParams(*v, volume, separation, pitch);
}

void SoundMixer::render(std::int16_t* out, std::size_t frames)
{
    platform::traceAudio(platform::kTraceStep, platform::kStepMixStart);
    if (music_)
        music_->render(out, frames);
    else
        std::fill(out, out + frames * 2, std::int16_t{0});

    platform::traceAudio(platform::kTraceStep, platform::kStepVoices);
    for (auto& v : voices_) {
        if (!v.data)
            continue;
        // Same scale as the original vol_lookup table: (s-128)*256*vol/127.
        const int lv = (v.leftVolume * 256) / 127;
        const int rv = (v.rightVolume * 256) / 127;
        std::int16_t* o = out;
        for (std::size_t i = 0; i < frames; ++i) {
            // Linear interpolation between the 11 kHz samples: repeating
            // each one (as before) adds harsh images above the sound.
            const int a = v.data[v.position];
            const int b = v.position + 1 < v.length ? v.data[v.position + 1] : a;
            const int s = a + (((b - a) * static_cast<int>(v.fraction)) >> 16) - 128;
            o[0] = clamp16(o[0] + s * lv);
            o[1] = clamp16(o[1] + s * rv);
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
    platform::traceAudio(platform::kTraceStep, platform::kStepMixDone);
}

} // namespace engine::audio
