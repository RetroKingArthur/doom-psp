// SPDX-License-Identifier: GPL-2.0-or-later
//
// An emulated OPL chip, as OplSynth plays on it: its registers written, its
// output rendered. Two of them: Nuked OPL3 (exact to the chip, the default)
// and DOSBox's DBOPL (several times cheaper, a little less exact). Another
// emulator is one more class.
//
// generate() runs on the PSP's Media Engine: no allocation, no C library
// beyond memset; reset() too (a choice changed while music plays).
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace engine::audio {

class OplChip
{
public:
    virtual ~OplChip() = default;
    virtual const char* name() const = 0;
    // Back to power-on, at `rate`. (OPL3 is chosen by a register, 0x105.)
    virtual void reset(std::uint32_t rate) = 0;
    virtual void write(std::uint16_t reg, std::uint8_t value) = 0;
    // `frames` stereo frames.
    virtual void generate(std::int16_t* out, std::size_t frames) = 0;
};

// Nuked OPL3 (third_party/nuked-opl3).
std::unique_ptr<OplChip> makeNukedChip();
// DOSBox's DBOPL (third_party/dbopl). Made on the main CPU: its tables.
std::unique_ptr<OplChip> makeDbOplChip();

} // namespace engine::audio
