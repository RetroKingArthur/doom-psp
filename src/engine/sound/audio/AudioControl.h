// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game's way to the audio (sound effects and music): commands to the
// AudioRenderer, which applies them at its next block (11.6 ms on the
// PSP), and what it says plays. Nothing here waits for the renderer or
// locks: a handle is given at once, and whether a sound still plays is
// read from the renderer's last status (at most a block old, as DOS Doom
// asked its sound card).
//
// What the renderer reads of the game's memory (a sound's samples, the
// instrument bank) must stay as it is until sync() says it is done with it.
// A score and a SoundFont become the renderer's; the one they replace comes
// back and is freed here (collect(), in every call).
//
// Game thread only.
//
#pragma once

#include "platform/Platform.h"
#include "sound/audio/AudioQueue.h"
#include "sound/audio/MusicPlayer.h"
#include "sound/audio/SoundMixer.h"

#include <array>
#include <memory>

namespace engine::audio {

class SoundFontSynth;

class AudioControl
{
public:
    // `system`: for the few waits (a full queue, sync()); null: none (tests,
    // which render by hand).
    AudioControl(AudioShared& shared, platform::Audio& audio, platform::System* system)
        : shared_(shared), audio_(audio), system_(system)
    {}

    // Sound effects. (The sample's memory: see above.)
    int startSound(int soundId, const SoundSample& sample, int volume, int separation);
    void stopSound(int handle);
    void updateSound(int handle, int volume, int separation);
    bool isPlaying(int handle);
    void stopAllSounds();

    // Music.
    void musicBank(const std::uint8_t* genmidi, std::size_t length);
    void musicScore(MusicPlayer::ScorePtr score);
    void musicUnload();
    void musicPlay(bool looping);
    void musicStop();
    void musicPause(bool paused);
    void musicVolume(int volume); // 0..15
    void musicSynth(MusicPlayer::Synth synth);
    // Whether the renderer plays a song (as of its last block).
    bool musicPlaying() const { return shared_.musicPlaying != 0; }
    // A measurement (-audioab): the renderer renders silence, only taking
    // commands, so the game's frame rate shows what rendering costs it.
    void idle(bool idle);
    // The reverb (SoundMixer::setReverb).
    void reverb(int mode, int amount, int room, int brightness);
    void musicFont(std::unique_ptr<SoundFontSynth> font); // (null: none)

    // Until the renderer has applied everything sent (before the game frees
    // what it may read). False if it did not within `timeoutMicros`.
    bool sync(std::uint32_t timeoutMicros = 200000);
    // Frees what the renderer gave back.
    void collect();
    // Commands lost to a full queue (only once the renderer had stopped).
    unsigned dropped() const { return dropped_; }

private:
    // False if it could not be sent: the queue full and the renderer
    // stopped (counted, logged).
    bool send(const AudioCommand& c);

    AudioShared& shared_;
    platform::Audio& audio_;
    platform::System* system_;
    int nextHandle_ = 1;
    unsigned dropped_ = 0;
    // Sounds started and maybe not yet applied: (handle, command number).
    struct Started
    {
        int handle = 0;
        std::uint32_t seq = 0;
    };
    std::array<Started, 16> started_{};
    std::size_t startedNext_ = 0;
};

} // namespace engine::audio
