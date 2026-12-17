// SPDX-License-Identifier: GPL-2.0-or-later
//
// How the game and the audio renderer talk without sharing their state: a
// ring of commands from the game, a ring of things given back to be freed,
// and a status the renderer publishes after each block. They live in
// platform::Audio::sharedMemory() (both sides see each other's writes as
// they are: the PSP's Media Engine has its own cache), and each ring has one
// writer and one reader, so no lock is needed: an index is moved only after
// what it covers is written, with platform::Audio::fence() between.
//
#pragma once

#include <cstddef>
#include <cstdint>

namespace engine::audio {

enum class AudioOp : std::uint32_t
{
    StartSound,    // a: handle, b: sound id, c: volume, d: separation; ptr, size, rate: the sample
    StopSound,     // a: handle
    UpdateSound,   // a: handle, c: volume, d: separation
    StopAllSounds, //
    MusicBank,     // ptr, size: a GENMIDI lump
    MusicScore,    // ptr: a MusicPlayer::Score (its events; empty: none), the one before given back
    MusicPlay,     // a: looping
    MusicStop,     //
    MusicPause,    // a: paused
    MusicVolume,   // a: 0..15
    MusicSynth,    // a: MusicPlayer::Synth
    MusicFont,     // ptr: a SoundFontSynth (or null), the one before given back
    Reverb,        // a: 0 off, 1 the music, 2 all; b, c, d: amount, room, brightness
    Idle,          // a: 1 renders silence, only taking commands (-audioab: what rendering costs)
};

struct AudioCommand
{
    AudioOp op;
    std::int32_t a, b, c, d;
    const void* ptr;
    std::uint32_t size;
    std::uint32_t rate;
};

// Something the renderer is done with, for the game to free.
struct AudioGarbage
{
    enum Kind : std::uint32_t
    {
        Score,
        SoundFont
    } kind;
    void* ptr;
};

template <typename T, std::uint32_t N>
struct AudioRing
{
    static_assert((N & (N - 1)) == 0, "a power of two");
    volatile std::uint32_t head; // written by the writer: one past the last item
    volatile std::uint32_t tail; // written by the reader: the next to read
    T items[N];

    bool empty() const { return head == tail; }
    bool full() const { return head - tail == N; }
    T& slot(std::uint32_t i) { return items[i & (N - 1)]; }
};

struct AudioShared
{
    static constexpr int kVoices = 8; // SoundMixer::kChannels

    AudioRing<AudioCommand, 256> commands;
    AudioRing<AudioGarbage, 16> garbage;
    // The status, after each block: the last command applied (its number:
    // commands.tail), the sounds still playing, the music.
    volatile std::uint32_t applied;
    volatile std::int32_t playing[kVoices]; // handles (0: none)
    volatile std::uint32_t musicPlaying;
};

} // namespace engine::audio
