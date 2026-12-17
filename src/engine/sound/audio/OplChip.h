// SPDX-License-Identifier: GPL-2.0-or-later
//
// An emulated OPL chip, as OplSynth plays on it: its registers written, its
// output rendered. DOSBox's DBOPL. (An emulator exact to the chip, Nuked
// OPL3, needed more than the PSP's Media Engine has: 15 to 21 ms for each
// 11.6 ms block. Another emulator is one more class.)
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

// DOSBox's DBOPL (third_party/dbopl). Made on the main CPU: its tables.
std::unique_ptr<OplChip> makeDbOplChip();

} // namespace engine::audio
