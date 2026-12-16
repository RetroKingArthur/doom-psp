// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/OplChip.h"

extern "C" {
#include "dbopl.h"
}

#include <algorithm>
#include <type_traits>

static_assert(std::is_trivially_copyable_v<Chip>, "a reset copies the chip at power-on");

namespace engine::audio {

namespace {

class alignas(64) DbOplChip final : public OplChip
{
public:
    DbOplChip() { DBOPL_InitTables(); } // (pow, sin: here, on the main CPU)
    const char* name() const override { return "DOSBox DBOPL"; }
    void reset(std::uint32_t rate) override
    {
        // Setting the chip up at a rate is costly: its tables, in double
        // precision, which the PSP's CPUs have no hardware for (on the Media
        // Engine, 1.8 s: a block of silence and stutter at every switch of
        // synth). So it is done once a rate, at the first reset (the main
        // CPU's, MusicPlayer::setOutputRate), and kept: a reset after is a
        // copy of that chip at power-on. (Its only pointers are to DBOPL's
        // own tables and functions: copied, they hold.)
        if (rate != poweredOnRate_) {
            Chip__Chip(&poweredOn_);
            Chip__Setup(&poweredOn_, rate);
            poweredOnRate_ = rate;
        }
        chip_ = poweredOn_;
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
    Chip poweredOn_{}; // (set up at poweredOnRate_; 0: not yet)
    std::uint32_t poweredOnRate_ = 0;
    bool opl3_ = false;
    Bit32s mix_[kChunk * 2] = {};
};

} // namespace

std::unique_ptr<OplChip> makeDbOplChip()
{
    return std::make_unique<DbOplChip>();
}

} // namespace engine::audio
