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

#include <cstddef>
#include <cstdint>

struct tsf;

namespace platform {
class File;
}

namespace engine::audio {

class SoundFontSynth
{
public:
    static constexpr int kVoices = 32;

    SoundFontSynth() = default;
    ~SoundFontSynth();
    SoundFontSynth(const SoundFontSynth&) = delete;
    SoundFontSynth& operator=(const SoundFontSynth&) = delete;

    // A SoundFont read from `file` (the main CPU, outside the audio lock:
    // it takes a while). False if it is none, or there is no memory for it.
    bool load(platform::File& file, int sampleRate);
    bool loaded() const { return font_ != nullptr; }
    // Its memory in bytes (its samples, mostly).
    std::size_t bytes() const { return bytes_; }

    void startSong(); // every channel to its defaults (program 0, drums on 9)
    void releaseAll();
    void pauseNotes();
    void setMusicVolume(int volume); // 0..15

    // MIDI channel numbering: 9 is percussion.
    void noteOn(int channel, int key, int velocity);
    void noteOff(int channel, int key);
    void programChange(int channel, int program);
    void channelVolume(int channel, int volume);
    void channelPan(int channel, int pan);
    void pitchBend(int channel, int value14);
    void allNotesOff(int channel);
    void allSoundOff(int channel);
    void resetControllers(int channel);

    void render(std::int16_t* out, std::size_t frames);

private:
    static constexpr int kChunk = 128;
    tsf* font_ = nullptr;
    std::size_t bytes_ = 0;
    float gain_ = 0.0f;
    alignas(64) float mix_[kChunk * 2] = {};
};

} // namespace engine::audio
