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
struct tsf_stream;

namespace platform {
class File;
}

namespace engine::audio {

class SoundFontSynth final : public MusicSynth
{
public:
    // 32 sound at once (tsf.h: TSF_VOICES_SOUNDING); the rest are for those
    // fading out to make room.
    static constexpr int kVoices = 48;

    SoundFontSynth() = default;
    ~SoundFontSynth() override;
    SoundFontSynth(const SoundFontSynth&) = delete;
    SoundFontSynth& operator=(const SoundFontSynth&) = delete;

    // A SoundFont read from `file` (the main CPU, outside the audio lock:
    // it takes a while). False if it is none, or there is no memory for it.
    bool load(platform::File& file, int sampleRate);
    // One already in memory, kept there for the program's life (built in):
    // its samples played where they are, not copied (a little-endian CPU).
    bool loadInPlace(const void* data, std::size_t bytes, int sampleRate);
    bool loaded() const { return font_ != nullptr; }
    // load() failed for want of memory (else: no SoundFont it can read).
    bool outOfMemory() const { return outOfMemory_; }
    // Its memory in bytes (its samples, mostly).
    std::size_t bytes() const { return bytes_; }
    // Where its samples are (its largest block; 0 bytes: in place, not
    // allocated).
    const void* samples() const { return samples_; }
    std::size_t samplesBytes() const { return samplesBytes_; }
    // The memory the samples of the fonts read are kept in: one block, as
    // large as the largest's, not given back to the heap with its font (so
    // nothing small takes its place) but the next font's.
    static std::size_t keptBytes();
    // That memory given back, if no font is in it.
    static void releaseKept();

    // MusicSynth. (A song's start: program 0 everywhere, the drum kit on 9.)
    const char* name() const override { return "SOUNDFONT"; }
    void startSong() override;
    void releaseAll() override;
    void setMusicVolume(int volume) override;
    void noteOn(int channel, int key, int velocity) override;
    void noteOff(int channel, int key) override;
    void programChange(int channel, int program) override;
    void pitchBend(int channel, int value14) override;
    void controller(int channel, int number, int value) override;
    int activeVoices() const override;
    void render(std::int16_t* out, std::size_t frames) override;

private:
    bool loadFrom(tsf_stream* stream, int sampleRate);
    static constexpr int kChunk = 128;
    tsf* font_ = nullptr;
    std::size_t bytes_ = 0;
    const void* samples_ = nullptr;
    std::size_t samplesBytes_ = 0;
    bool outOfMemory_ = false;
    float gain_ = 0.0f;
    alignas(64) float mix_[kChunk * 2] = {};
};

} // namespace engine::audio
