// SPDX-License-Identifier: GPL-2.0-or-later
//
// MUS music: sequencer + 2-operator FM synthesizer, rendered as an AudioSource.
//
// Doom's music is stored as MUS scores and was originally played on an OPL2
// (AdLib/Sound Blaster) FM chip using the instrument patches in the IWAD's
// GENMIDI lump. This player interprets MUS directly and voices it with a
// compact FM synthesizer driven by those same GENMIDI patches (envelopes,
// waveforms, feedback, connection mode, double voices, percussion map), so
// the soundtrack keeps its characteristic sound without a MIDI synth.
//
// Thread model: same as SoundMixer -- render() on the audio thread, the rest
// on the game thread under platform::AudioLock.
//
#pragma once

#include "platform/Platform.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace engine::audio {

// 64-byte aligned like SoundMixer (it may be rendered on the Media Engine).
class alignas(64) MusicPlayer final : public platform::AudioSource
{
public:
    MusicPlayer();
    ~MusicPlayer() override;

    void setOutputRate(int rate);

    // GENMIDI lump contents. Must stay alive for the player's lifetime.
    // Without a bank, music is silent.
    void setInstrumentBank(const std::uint8_t* genmidi, std::size_t length);

    // Takes a view of a MUS lump; the data must stay alive until unload().
    // Returns false if the data is not a MUS score.
    bool load(const std::uint8_t* data, std::size_t length);

    // load() in two parts. Converting a score (thousands of events) takes a
    // while and touches nothing render() reads, so it can run without the
    // audio lock; only install() needs it, and is quick.
    struct Score;
    struct ScoreDeleter
    {
        void operator()(Score* score) const;
    };
    using ScorePtr = std::unique_ptr<Score, ScoreDeleter>;
    ScorePtr convert(const std::uint8_t* data, std::size_t length) const;
    bool install(ScorePtr score); // false (and nothing loaded) if null
    void unload();

    void play(bool looping);
    void stop();
    void pause(bool paused);
    void setVolume(int volume); // 0..15

    void render(std::int16_t* out, std::size_t frames) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace engine::audio
