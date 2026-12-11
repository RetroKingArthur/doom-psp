// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sound lumps as the mixer plays them (SoundSample: unsigned 8-bit mono).
// DMX's own format, as the original games have them, is played where it
// lies; WAV (PCM: 8-bit unsigned or 16-bit signed, mono or stereo), which
// mods add, is converted into `converted`, which must then be kept as long
// as the sample plays. The rate stays as the lump has it: the mixer
// resamples.
//
#pragma once

#include "sound/audio/SoundMixer.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace engine::audio {

// A sound lump's samples; empty (no data) if it is neither.
SoundSample decodeSoundLump(const std::uint8_t* data, std::size_t size,
                            std::vector<std::uint8_t>& converted);

} // namespace engine::audio
