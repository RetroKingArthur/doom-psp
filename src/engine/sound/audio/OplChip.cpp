// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/OplChip.h"

extern "C" {
#include "dbopl.h"
}

#include <algorithm>

namespace engine::audio {

namespace {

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
                    out[i] = clamp((mix_[i] * kGainOpl3) >> 8);
            } else { // (OPL2: one side, on both)
                Chip__GenerateBlock2(&chip_, n, mix_);
                for (std::size_t i = 0; i < n; ++i)
                    out[i * 2] = out[i * 2 + 1] = clamp((mix_[i] * kGainOpl2) >> 8);
            }
            out += n * 2;
            frames -= n;
        }
    }

private:
    static constexpr std::size_t kChunk = 256;
    // Its level matched to a SoundFont's as heard (LUFS, over DOOM's
    // songs): the chip's sound has less of the treble the ear hears best,
    // so at the same signal level it sounded 3 dB quieter (OPL3), 4 dB
    // (OPL2). In 1/256ths: +3 dB, +4 dB. (DOOM's loudest songs at full
    // volume peak at 28,000 with it, under the clamp.)
    static constexpr std::int32_t kGainOpl3 = 362;
    static constexpr std::int32_t kGainOpl2 = 406;
    static std::int16_t clamp(std::int32_t v)
    {
        return static_cast<std::int16_t>(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    Chip chip_{};
    bool opl3_ = false;
    Bit32s mix_[kChunk * 2] = {};
};

} // namespace

std::unique_ptr<OplChip> makeDbOplChip()
{
    return std::make_unique<DbOplChip>();
}

} // namespace engine::audio
