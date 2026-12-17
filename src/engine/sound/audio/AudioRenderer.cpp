// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/AudioRenderer.h"

#include "sound/audio/SoundFontSynth.h"

#include <cstring>

static_assert(engine::audio::AudioShared::kVoices == engine::audio::SoundMixer::kChannels,
              "a status slot a voice");

namespace engine::audio {

AudioRenderer::AudioRenderer(AudioShared& shared, platform::Audio& audio)
    : shared_(shared), audio_(audio)
{
    mixer_.setMusicSource(&music_);
}

void AudioRenderer::setOutputRate(int rate)
{
    mixer_.setOutputRate(rate);
    music_.setOutputRate(rate);
}

bool AudioRenderer::giveBack(AudioGarbage::Kind kind, void* ptr)
{
    if (!ptr)
        return true;
    AudioRing<AudioGarbage, 16>& g = shared_.garbage;
    if (g.full())
        return false;
    AudioGarbage& slot = g.slot(g.head);
    slot.kind = kind;
    slot.ptr = ptr;
    audio_.fence();
    g.head = g.head + 1;
    return true;
}

bool AudioRenderer::apply(const AudioCommand& c)
{
    platform::Audio& audio = audio_;
    switch (c.op) {
    case AudioOp::StartSound:
        // (Its samples were made visible by the game when it loaded them;
        // a copy of that memory from before, in this side's cache, dropped.)
        audio.acquire(c.ptr, c.size);
        mixer_.start(c.a, c.b, SoundSample{static_cast<const std::uint8_t*>(c.ptr), c.size, c.rate},
                     c.c, c.d);
        break;
    case AudioOp::StopSound:
        mixer_.stop(c.a);
        break;
    case AudioOp::UpdateSound:
        mixer_.update(c.a, c.c, c.d);
        break;
    case AudioOp::StopAllSounds:
        mixer_.stopAll();
        break;
    case AudioOp::MusicBank:
        audio.acquire(c.ptr, c.size);
        music_.setInstrumentBank(static_cast<const std::uint8_t*>(c.ptr), c.size);
        break;
    case AudioOp::MusicScore: {
        if (shared_.garbage.full())
            return false;
        audio.acquireAll(); // (a score's events: the game's memory, all of it)
        MusicPlayer::ScorePtr old = music_.swapScore(
            MusicPlayer::ScorePtr(static_cast<MusicPlayer::Score*>(const_cast<void*>(c.ptr))));
        giveBack(AudioGarbage::Score, old.release()); // (only read here: nothing written back)
        break;
    }
    case AudioOp::MusicPlay:
        music_.play(c.a != 0);
        break;
    case AudioOp::MusicStop:
        music_.stop();
        break;
    case AudioOp::MusicPause:
        music_.pause(c.a != 0);
        break;
    case AudioOp::MusicVolume:
        music_.setVolume(c.a);
        break;
    case AudioOp::MusicSynth:
        music_.setSynth(static_cast<MusicPlayer::Synth>(c.a));
        break;
    case AudioOp::Reverb:
        mixer_.setReverb(c.a, c.b, c.c, c.d);
        break;
    case AudioOp::Idle:
        idle_ = c.a != 0;
        break;
    case AudioOp::MusicFont: {
        if (shared_.garbage.full())
            return false;
        audio.acquireAll(); // (a SoundFont: many blocks of the game's memory)
        std::unique_ptr<SoundFontSynth> old = music_.setSoundFont(std::unique_ptr<SoundFontSynth>(
            static_cast<SoundFontSynth*>(const_cast<void*>(c.ptr))));
        // Its voices were written here: back to memory before the game
        // frees it (a line of it left in this cache could land on what
        // the game puts there next).
        if (old)
            audio.giveBackAll();
        giveBack(AudioGarbage::SoundFont, old.release());
        break;
    }
    }
    return true;
}

void AudioRenderer::render(std::int16_t* out, std::size_t frames)
{
    platform::Audio& audio = audio_;
    AudioRing<AudioCommand, 256>& commands = shared_.commands;
    std::uint32_t ops = 0; // (for the log: what the slowest block did)
    while (!commands.empty()) {
        const AudioCommand c = commands.slot(commands.tail);
        if (!apply(c))
            break; // (no room to give back yet: this one waits a block)
        ops |= 1u << (static_cast<std::uint32_t>(c.op) & 31);
        audio.fence();
        commands.tail = commands.tail + 1;
    }

    platform::traceAudio(platform::kTraceOps, ops);
    if (idle_)
        std::memset(out, 0, frames * 2 * sizeof(std::int16_t));
    else
        mixer_.render(out, frames);

    std::int32_t playing[AudioShared::kVoices];
    mixer_.handles(playing);
    for (int i = 0; i < AudioShared::kVoices; ++i)
        shared_.playing[i] = playing[i];
    shared_.musicPlaying = music_.playing() ? 1 : 0;
    audio.fence();
    shared_.applied = commands.tail;
}

} // namespace engine::audio
