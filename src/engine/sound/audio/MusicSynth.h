// SPDX-License-Identifier: GPL-2.0-or-later
//
// What plays the music's notes: a synthesizer MusicPlayer drives. Each is
// one class behind this interface (OplSynth: the OPL chip as DOS Doom had
// it; SoundFontSynth: a SoundFont's recorded instruments), so another is one
// more class and one more choice in SETTINGS' MUSIC PLAYED ON.
//
// MusicPlayer reads the score and calls these at each event's sample, then
// render() for the samples up to the next. Channels are MIDI's (9 is
// percussion), values MIDI's (0..127; the pitch bend 14-bit).
//
// render() and the events run on the PSP's Media Engine: an implementation
// allocates nothing there and calls nothing of the C library (it sets up
// everything it needs beforehand, on the main CPU, under the audio lock).
//
#pragma once

#include <cstddef>
#include <cstdint>

namespace engine::audio {

class MusicSynth
{
public:
    virtual ~MusicSynth() = default;

    // For the log and SETTINGS.
    virtual const char* name() const = 0;

    // A song starts or loops: every channel to its defaults.
    virtual void startSong() = 0;
    // Every note let go (a song stopped, the synthesizer changed).
    virtual void releaseAll() = 0;
    // The game paused: notes let go as the synthesizer's original did.
    virtual void pauseNotes() { releaseAll(); }
    // The music's volume, 0..15 (the menu's).
    virtual void setMusicVolume(int volume) = 0;

    virtual void noteOn(int channel, int key, int velocity) = 0;
    virtual void noteOff(int channel, int key) = 0;
    virtual void programChange(int channel, int program) = 0;
    virtual void pitchBend(int channel, int value14) = 0;
    // A MIDI controller (7 volume, 10 pan, 64 sustain, 11 expression, 0 and 32
    // bank, 101/100/6 the pitch bend range, 120 all sounds off, 121 reset,
    // 123 all notes off...); each takes those it knows (Doom's DMX: 7, 10, 123).
    virtual void controller(int channel, int number, int value) = 0;

    // Notes sounding now (the log, when a block is slow).
    virtual int activeVoices() const = 0;

    // `frames` stereo frames at the output rate.
    virtual void render(std::int16_t* out, std::size_t frames) = 0;
};

} // namespace engine::audio
