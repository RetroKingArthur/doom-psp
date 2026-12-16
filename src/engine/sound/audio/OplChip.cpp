// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/OplChip.h"

#include "opl3.h"
extern "C" {
#include "dbopl.h"
}

#include <algorithm>

namespace engine::audio {

namespace {

class alignas(64) NukedChip final : public OplChip
{
public:
    const char* name() const override { return "Nuked OPL3"; }
    void reset(std::uint32_t rate) override { OPL3_Reset(&chip_, rate); }
    void write(std::uint16_t reg, std::uint8_t value) override
    {
        OPL3_WriteReg(&chip_, reg, value);
    }
    void generate(std::int16_t* out, std::size_t frames) override
    {
        for (std::size_t i = 0; i < frames; ++i, out += 2)
            OPL3_GenerateResampled(&chip_, out);
    }

private:
    opl3_chip chip_{};
};

class alignas(64) DbOplChip final : public OplChip
{
public:
    DbOplChip() { DBOPL_InitTables(); } // (pow, sin: here, on the main CPU)
    const char* name() const override { return "DOSBox DBOPL"; }
    void reset(std::uint32_t rate) override
    {
        Chip__Chip(&chip_);
        Chip__Setup(&chip_, rate);
        opl3_ = false;
    }
    void write(std::uint16_t reg, std::uint8_t value) override
    {
        if (reg == 0x105)
            opl3_ = (value & 1) != 0;
        Chip__WriteReg(&chip_, reg, value);
    }
    void generate(std::int16_t* out, std::size_t frames) override
    {
        while (frames > 0) {
            const std::size_t n = std::min<std::size_t>(frames, kChunk);
            if (opl3_) {
                Chip__GenerateBlock3(&chip_, n, mix_);
                for (std::size_t i = 0; i < n * 2; ++i)
                    out[i] = clamp(mix_[i]);
            } else { // (OPL2: one side, on both)
                Chip__GenerateBlock2(&chip_, n, mix_);
                for (std::size_t i = 0; i < n; ++i)
                    out[i * 2] = out[i * 2 + 1] = clamp(mix_[i]);
            }
            out += n * 2;
            frames -= n;
        }
    }

private:
    static constexpr std::size_t kChunk = 256;
    static std::int16_t clamp(std::int32_t v)
    {
        return static_cast<std::int16_t>(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    Chip chip_{};
    bool opl3_ = false;
    Bit32s mix_[kChunk * 2] = {};
};

} // namespace

std::unique_ptr<OplChip> makeNukedChip()
{
    return std::make_unique<NukedChip>();
}

std::unique_ptr<OplChip> makeDbOplChip()
{
    return std::make_unique<DbOplChip>();
}

} // namespace engine::audio
