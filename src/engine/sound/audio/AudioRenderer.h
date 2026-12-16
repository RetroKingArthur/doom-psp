// SPDX-License-Identifier: GPL-2.0-or-later
//
// The audio renderer: the sound effects' mixer and the music player, and the
// only code that touches them once audio runs. It is the platform's
// AudioSource: at the start of each block it applies the game's commands
// (AudioQueue.h), then renders, then publishes what plays. On the PSP it runs
// on the Media Engine, which then needs no lock and keeps its cache.
//
// The game talks to it only through AudioControl.
//
#pragma once

#include "platform/Platform.h"
#include "sound/audio/AudioQueue.h"
#include "sound/audio/MusicPlayer.h"
#include "sound/audio/SoundMixer.h"

namespace engine::audio {

class alignas(64) AudioRenderer final : public platform::AudioSource
{
public:
    AudioRenderer(AudioShared& shared, platform::Audio& audio);

    // Before audio starts (the main CPU's, then the renderer's only).
    void setOutputRate(int rate);

    void render(std::int16_t* out, std::size_t frames) override;

private:
    // False when it must wait for room to give something back (next block).
    bool apply(const AudioCommand& c);
    bool giveBack(AudioGarbage::Kind kind, void* ptr);

    AudioShared& shared_;
    platform::Audio& audio_;
    SoundMixer mixer_;
    bool idle_ = false; // (AudioOp::Idle)
    MusicPlayer music_;
};

} // namespace engine::audio
