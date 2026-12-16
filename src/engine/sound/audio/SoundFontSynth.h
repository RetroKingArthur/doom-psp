// SPDX-License-Identifier: GPL-2.0-or-later
//
// General MIDI music on a SoundFont (.sf2): recorded instruments rather than
// the OPL chip's FM. TinySoundFont (third_party/tinysoundfont, MIT) plays
// the notes; MusicPlayer's sequencer gives them.
//
// It is rendered on the PSP's Media Engine, so after load() it allocates
// nothing and calls nothing of the C library: its voices and channels are
// set up by load(), on the main CPU, and its maths are its own.
//
#pragma once

#include "sound/audio/MusicSynth.h"

#include <cstddef>
#include <cstdint>

struct tsf;

namespace platform {
class File;
}

namespace engine::audio {

class SoundFontSynth final : public MusicSynth
{
public:
    static constexpr int kVoices = 32;

    SoundFontSynth() = default;
    ~SoundFontSynth() override;
    SoundFontSynth(const SoundFontSynth&) = delete;
    SoundFontSynth& operator=(const SoundFontSynth&) = delete;

    // A SoundFont read from `file` (the main CPU, outside the audio lock:
    // it takes a while). False if it is none, or there is no memory for it.
    bool load(platform::File& file, int sampleRate);
    bool loaded() const { return font_ != nullptr; }
    // Its memory in bytes (its samples, mostly).
    std::size_t bytes() const { return bytes_; }

    // MusicSynth. (A song's start: program 0 everywhere, the drum kit on 9.)
    const char* name() const override { return "SOUNDFONT"; }
    void startSong() override;
    void releaseAll() override;
    void setMusicVolume(int volume) override;
    void noteOn(int channel, int key, int velocity) override;
    void noteOff(int channel, int key) override;
    void programChange(int channel, int program) override;
    void channelVolume(int channel, int volume) override;
    void channelPan(int channel, int pan) override;
    void pitchBend(int channel, int value14) override;
    void allNotesOff(int channel) override;
    void allSoundOff(int channel) override;
    void resetControllers(int channel) override;
    int activeVoices() const override;
    void render(std::int16_t* out, std::size_t frames) override;

private:
    static constexpr int kChunk = 128;
    tsf* font_ = nullptr;
    std::size_t bytes_ = 0;
    float gain_ = 0.0f;
    alignas(64) float mix_[kChunk * 2] = {};
};

} // namespace engine::audio
