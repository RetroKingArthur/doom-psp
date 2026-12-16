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
    designLowpass();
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

void SoundMixer::setOutputRate(int rate)
{
    outputRate_ = rate;
    designLowpass();
}

// A 4th-order Butterworth low-pass at 5 kHz: two biquad sections (Q 0.541
// and 1.307). An 11 kHz sound has nothing of its own above 5.5 kHz.
void SoundMixer::designLowpass()
{
    constexpr float kCornerHz = 5000.0f;
    constexpr float kQ[2] = {0.54119610f, 1.30656296f};
    constexpr float kPi = 3.14159265f;
    const float w = 2.0f * kPi * kCornerHz / static_cast<float>(outputRate_);
    const float cw = std::cos(w);
    for (int i = 0; i < 2; ++i) {
        const float alpha = std::sin(w) / (2.0f * kQ[i]);
        const float a0 = 1.0f + alpha;
        Biquad& bq = lowpass_[i];
        bq.b0 = (1.0f - cw) * 0.5f / a0;
        bq.b1 = (1.0f - cw) / a0;
        bq.b2 = bq.b0;
        bq.a1 = -2.0f * cw / a0;
        bq.a2 = (1.0f - alpha) / a0;
    }
}

bool SoundMixer::mixVoices(int frames)
{
    // Up to this rate a sound is low-passed (Doom's are 11025 Hz; a mod's of
    // 22 or 44 kHz have their own highs, and are left as they are).
    constexpr std::uint32_t kNarrowRate = 12000;
    std::fill(narrow_.begin(), narrow_.end(), 0);
    std::fill(wide_.begin(), wide_.end(), 0);
    bool anyNarrow = false;
    for (auto& v : voices_) {
        if (!v.data)
            continue;
        const bool narrow = v.rate <= kNarrowRate;
        anyNarrow = anyNarrow || narrow;
        std::int32_t* o = narrow ? narrow_.data() : wide_.data();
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
    return anyNarrow;
}

void SoundMixer::lowpass(int frames, bool input)
{
    // Filter state this small (a thousandth of a step) is let go, so a quiet
    // bus does not decay on into denormals, slow on any FPU.
    constexpr float kFlush = 0.001f;
    auto flush = [](float v) { return (v > -kFlush && v < kFlush) ? 0.0f : v; };
    for (Biquad& bq : lowpass_) {
        // Silent and settled: nothing to do (a section still ringing feeds
        // the next, which then runs too).
        if (!input && bq.z1[0] == 0.0f && bq.z1[1] == 0.0f && bq.z2[0] == 0.0f && bq.z2[1] == 0.0f)
            continue;
        input = true;
        for (int c = 0; c < 2; ++c) {
            float z1 = bq.z1[c];
            float z2 = bq.z2[c];
            for (int i = 0; i < frames; ++i) {
                const auto x = static_cast<float>(narrow_[i * 2 + c]);
                const float y = bq.b0 * x + z1;
                z1 = bq.b1 * x - bq.a1 * y + z2;
                z2 = bq.b2 * x - bq.a2 * y;
                narrow_[i * 2 + c] = static_cast<std::int32_t>(y);
            }
            bq.z1[c] = flush(z1);
            bq.z2[c] = flush(z2);
        }
    }
}

// The limiter. A frame leaves the delay two chunks after it came in. When a
// chunk has come in whole, the gain for the chunk to go out next is planned:
// a straight ramp from where the last one ended to the lower of the gains
// that chunk and the one after it need. Every frame then goes out at or
// under the gain its own chunk needs, and the gain never jumps (a step, even
// down, is a click). Going up again it moves 1/32 of the way a chunk
// (about 50 ms to recover).
void SoundMixer::limit(std::int32_t left, std::int32_t right, std::int16_t* out)
{
    constexpr int kCeiling = 30000; // under full scale: the clamp never acts
    constexpr int kReleaseShift = 5;

    std::int32_t* slot = &delay_[static_cast<std::size_t>(delayPos_) * 2];
    out[0] = clamp16(static_cast<int>((static_cast<std::int64_t>(slot[0]) * gain_) >> 16));
    out[1] = clamp16(static_cast<int>((static_cast<std::int64_t>(slot[1]) * gain_) >> 16));
    slot[0] = left;
    slot[1] = right;
    delayPos_ = (delayPos_ + 1) % kDelayFrames;
    gain_ += gainStep_;

    const int absLeft = static_cast<int>(left < 0 ? -left : left);
    const int absRight = static_cast<int>(right < 0 ? -right : right);
    chunkPeak_ = std::max({chunkPeak_, absLeft, absRight});
    if (++chunkCount_ < kChunkFrames)
        return;
    const int target =
        chunkPeak_ <= kCeiling
            ? kGainUnity
            : static_cast<int>((static_cast<std::int64_t>(kCeiling) << 16) / chunkPeak_);
    gain_ = gainEnd_; // exactly where the ramp was to end
    int end = std::min(waitingTarget_, target);
    if (end > gain_)
        end = gain_ + ((end - gain_) >> kReleaseShift);
    gainEnd_ = end;
    gainStep_ = (end - gain_) / kChunkFrames;
    waitingTarget_ = target;
    chunkPeak_ = 0;
    chunkCount_ = 0;
}

void SoundMixer::render(std::int16_t* out, std::size_t frames)
{
    platform::traceAudio(platform::kTraceStep, platform::kStepMixStart);
    if (music_)
        music_->render(out, frames);
    else
        std::fill(out, out + frames * 2, std::int16_t{0});

    platform::traceAudio(platform::kTraceStep, platform::kStepVoices);
    for (std::size_t done = 0; done < frames; done += kChunkFrames) {
        const int n = static_cast<int>(std::min<std::size_t>(kChunkFrames, frames - done));
        lowpass(n, mixVoices(n));
        std::int16_t* o = out + done * 2;
        for (int i = 0; i < n; ++i, o += 2)
            limit(o[0] + narrow_[i * 2] + wide_[i * 2],
                  o[1] + narrow_[i * 2 + 1] + wide_[i * 2 + 1], o);
    }
    platform::traceAudio(platform::kTraceStep, platform::kStepMixDone);
}

} // namespace engine::audio
