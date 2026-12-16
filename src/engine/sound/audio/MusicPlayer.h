// SPDX-License-Identifier: GPL-2.0-or-later
//
// MUS and MIDI music, played as Doom played it on DOS: through its OPL music
// driver on an emulated OPL chip (OplSynth), or on a SoundFont
// (SoundFontSynth): each a MusicSynth; rendered as an AudioSource.
//
// Doom's music is stored as MUS scores and was played on an OPL2 (AdLib,
// Sound Blaster) FM chip with the instrument patches of the IWAD's GENMIDI
// lump. Scores (MUS, or MIDI from mods) are converted to timestamped events
// first; the driver turns each into the chip's register writes, as Doom's
// DMX library did, and the chip is emulated sample by sample.
//
// Thread model: same as SoundMixer -- render() on the audio thread, the rest
// on the game thread before audio starts; once it runs, the AudioRenderer
// alone (the game: AudioControl).
//
#pragma once

#include "platform/Platform.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace engine::audio {

class SoundFontSynth;

// 64-byte aligned like SoundMixer (it may be rendered on the Media Engine).
class alignas(64) MusicPlayer final : public platform::AudioSource
{
public:
    MusicPlayer();
    ~MusicPlayer() override;

    void setOutputRate(int rate);

    // What plays the music: the OPL chip as OPL2 (9 voices, as Doom on a
    // Sound Blaster) or OPL3 (18, stereo; DMX's -opl3), or a SoundFont's
    // recorded instruments (General MIDI). Changing it cuts what sounds; the
    // song goes on. Under the audio lock, as everything but render().
    enum class Synth
    {
        Opl2,
        Opl3,
        SoundFont
    };
    void setSynth(Synth synth);
    Synth synth() const;
    // The SoundFont (loaded beforehand, without the lock: SoundFontSynth::
    // load). The player keeps it; the old one is given back to be freed
    // outside the lock. Without one, Synth::SoundFont plays on OPL2.
    std::unique_ptr<SoundFontSynth> setSoundFont(std::unique_ptr<SoundFontSynth> font);

    // GENMIDI lump contents (copied).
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
    static std::size_t events(const Score& score); // (for the log)
    // Where its events are, and how many bytes (AudioControl::musicScore).
    static const void* eventData(const Score& score);
    static std::size_t eventBytes(const Score& score);
    bool install(ScorePtr score); // false (and nothing loaded) if null
    void unload();
    // As install(), but the score taken out is given back rather than freed
    // (the renderer frees nothing, nor allocates: the game does). Null:
    // none (unloading). The player holds the score object itself and never
    // writes it.
    ScorePtr swapScore(ScorePtr score);
    // A song plays (looping or not, paused or not).
    bool playing() const;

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
