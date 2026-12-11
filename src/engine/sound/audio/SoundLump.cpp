// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/SoundLump.h"

#include <algorithm>
#include <cstring>

namespace engine::audio {

namespace {

std::uint32_t u16(const std::uint8_t* p)
{
    return p[0] | (p[1] << 8);
}

std::uint32_t u32(const std::uint8_t* p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

// DMX: u16 format (3), u16 rate, u32 length, then 16 pad bytes, the
// samples and 16 pad bytes (pads excluded here). A view of `data`.
SoundSample decodeDmx(const std::uint8_t* data, std::size_t size)
{
    SoundSample sample;
    if (size < 8 || u16(data) != 3)
        return sample;
    const std::uint32_t rate = u16(data + 2);
    std::uint32_t length =
        std::min<std::uint32_t>(u32(data + 4), static_cast<std::uint32_t>(size - 8));
    const std::uint8_t* pcm = data + 8;
    // Strip the 16-byte DMX padding when present.
    if (length > 32) {
        pcm += 16;
        length -= 32;
    }
    sample.data = pcm;
    sample.length = length;
    sample.rate = rate ? rate : 11025;
    return sample;
}

// WAV: "RIFF", size, "WAVE", then chunks (id, size, data, padded to even
// sizes); "fmt " says the format, "data" holds the samples.
SoundSample decodeWav(const std::uint8_t* data, std::size_t size,
                      std::vector<std::uint8_t>& converted)
{
    SoundSample sample;
    if (size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0)
        return sample;
    std::uint32_t format = 0, channels = 0, rate = 0, bits = 0;
    const std::uint8_t* pcm = nullptr;
    std::uint32_t bytes = 0;
    for (std::size_t at = 12; at + 8 <= size;) {
        const std::uint8_t* chunk = data + at;
        const std::uint32_t length =
            std::min<std::uint32_t>(u32(chunk + 4), static_cast<std::uint32_t>(size - at - 8));
        if (std::memcmp(chunk, "fmt ", 4) == 0 && length >= 16) {
            format = u16(chunk + 8);
            channels = u16(chunk + 10);
            rate = u32(chunk + 12);
            bits = u16(chunk + 22);
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            pcm = chunk + 8;
            bytes = length;
        }
        at += 8 + length + (length & 1);
    }
    // PCM only (format 1; 0xfffe, the extensible header, names PCM too).
    if (!pcm || (format != 1 && format != 0xfffe) || channels < 1 || channels > 2 || rate == 0 ||
        (bits != 8 && bits != 16))
        return sample;
    const std::uint32_t frameBytes = channels * (bits / 8);
    const std::uint32_t frames = bytes / frameBytes;
    if (frames == 0)
        return sample;
    if (bits == 8 && channels == 1) {
        sample.data = pcm; // as the mixer takes it already
    } else {
        converted.resize(frames);
        for (std::uint32_t f = 0; f < frames; ++f) {
            const std::uint8_t* in = pcm + f * frameBytes;
            int sum = 0; // signed 16-bit, channels added
            for (std::uint32_t c = 0; c < channels; ++c)
                sum += bits == 8 ? (in[c] - 128) * 256 : static_cast<std::int16_t>(u16(in + c * 2));
            converted[f] = static_cast<std::uint8_t>(sum / static_cast<int>(channels) / 256 + 128);
        }
        sample.data = converted.data();
    }
    sample.length = frames;
    sample.rate = rate;
    return sample;
}

} // namespace

SoundSample decodeSoundLump(const std::uint8_t* data, std::size_t size,
                            std::vector<std::uint8_t>& converted)
{
    if (!data)
        return {};
    const SoundSample dmx = decodeDmx(data, size);
    return dmx.data ? dmx : decodeWav(data, size, converted);
}

} // namespace engine::audio
