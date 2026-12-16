// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/AudioControl.h"

#include "platform/Platform.h"
#include "sound/audio/SoundFontSynth.h"

#include <cstdio>

namespace engine::audio {

bool AudioControl::send(const AudioCommand& c)
{
    collect();
    AudioRing<AudioCommand, 256>& ring = shared_.commands;
    // Full (it holds 256; the game sends a few a block, the renderer takes
    // them all at each): waited out for as long as the renderer goes on
    // taking them, so none is lost while it runs. Only a renderer that has
    // stopped (nothing taken for kStalledMicros) loses it, and that is said
    // in the log.
    constexpr std::uint64_t kStalledMicros = 50000;
    if (ring.full()) {
        std::uint32_t seen = ring.tail;
        std::uint64_t since = system_ ? system_->microseconds() : 0;
        while (ring.full()) {
            if (!system_ || system_->microseconds() - since > kStalledMicros) {
                if (dropped_++ < 8 && system_) {
                    char line[96];
                    std::snprintf(line, sizeof(line),
                                  "audio: command queue full, the renderer stopped: %u dropped\n",
                                  dropped_);
                    system_->log(line);
                }
                return false;
            }
            system_->sleepMicroseconds(1000);
            if (ring.tail != seen) { // (taking them: it runs)
                seen = ring.tail;
                since = system_->microseconds();
            }
        }
    }
    ring.slot(ring.head) = c;
    audio_.fence();
    ring.head = ring.head + 1;
    return true;
}

void AudioControl::collect()
{
    AudioRing<AudioGarbage, 16>& g = shared_.garbage;
    if (g.empty())
        return;
    // (The renderer wrote some of it, and wrote it back: this CPU's own,
    // older copies dropped before it is read and freed.)
    audio_.receiveAll();
    while (!g.empty()) {
        const AudioGarbage item = g.slot(g.tail);
        if (item.kind == AudioGarbage::Score)
            MusicPlayer::ScoreDeleter()(static_cast<MusicPlayer::Score*>(item.ptr));
        else
            delete static_cast<SoundFontSynth*>(item.ptr);
        audio_.fence();
        g.tail = g.tail + 1;
    }
}

bool AudioControl::sync(std::uint32_t timeoutMicros)
{
    const std::uint64_t start = system_ ? system_->microseconds() : 0;
    while (shared_.applied != shared_.commands.head) {
        if (!system_ || system_->microseconds() - start > timeoutMicros)
            return false;
        system_->sleepMicroseconds(1000);
    }
    collect();
    return true;
}

int AudioControl::startSound(int soundId, const SoundSample& sample, int volume, int separation)
{
    if (!sample.data || sample.length == 0)
        return 0;
    const int handle = nextHandle_++;
    if (nextHandle_ <= 0)
        nextHandle_ = 1;
    const std::uint32_t seq = shared_.commands.head;
    if (!send({AudioOp::StartSound, handle, soundId, volume, separation, sample.data, sample.length,
               sample.rate}))
        return 0;
    started_[startedNext_] = {handle, seq};
    startedNext_ = (startedNext_ + 1) % started_.size();
    return handle;
}

void AudioControl::stopSound(int handle)
{
    send({AudioOp::StopSound, handle, 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::updateSound(int handle, int volume, int separation)
{
    send({AudioOp::UpdateSound, handle, 0, volume, separation, nullptr, 0, 0});
}

bool AudioControl::isPlaying(int handle)
{
    collect();
    // Started and not applied yet: playing (it will be, at the next block).
    const std::uint32_t applied = shared_.applied;
    for (const Started& s : started_)
        if (s.handle == handle && static_cast<std::int32_t>(s.seq - applied) >= 0)
            return true;
    for (const volatile std::int32_t& playing : shared_.playing)
        if (playing == handle)
            return true;
    return false;
}

void AudioControl::stopAllSounds()
{
    send({AudioOp::StopAllSounds, 0, 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::musicBank(const std::uint8_t* genmidi, std::size_t length)
{
    if (genmidi)
        audio_.publish(genmidi, length);
    if (send({AudioOp::MusicBank, 0, 0, 0, 0, genmidi, static_cast<std::uint32_t>(length), 0}))
        sync(); // (copied as it is applied: then it may go)
}

void AudioControl::musicScore(MusicPlayer::ScorePtr score)
{
    if (score) // (its events: where the renderer reads them)
        audio_.publish(MusicPlayer::eventData(*score), MusicPlayer::eventBytes(*score));
    audio_.publishAll(); // (its events: the renderer reads them)
    // The renderer's from now on (given back when replaced; null: none).
    MusicPlayer::Score* raw = score.release();
    if (!send({AudioOp::MusicScore, 0, 0, 0, 0, raw, 0, 0}))
        MusicPlayer::ScoreDeleter()(raw);
}

void AudioControl::musicUnload()
{
    musicScore(nullptr);
}

void AudioControl::musicPlay(bool looping)
{
    send({AudioOp::MusicPlay, looping ? 1 : 0, 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::musicStop()
{
    send({AudioOp::MusicStop, 0, 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::musicPause(bool paused)
{
    send({AudioOp::MusicPause, paused ? 1 : 0, 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::musicVolume(int volume)
{
    send({AudioOp::MusicVolume, volume, 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::musicSynth(MusicPlayer::Synth synth)
{
    send({AudioOp::MusicSynth, static_cast<std::int32_t>(synth), 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::reverb(int mode, int amount, int room, int brightness)
{
    send({AudioOp::Reverb, mode, amount, room, brightness, nullptr, 0, 0});
}

void AudioControl::idle(bool idle)
{
    send({AudioOp::Idle, idle ? 1 : 0, 0, 0, 0, nullptr, 0, 0});
}

void AudioControl::musicFont(std::unique_ptr<SoundFontSynth> font)
{
    if (font && font->samplesBytes()) // (its samples: where the renderer reads them)
        audio_.publish(font->samples(), font->samplesBytes());
    audio_.publishAll(); // (the font: many blocks of memory)
    // The renderer's from now on (given back when replaced).
    SoundFontSynth* raw = font.release();
    if (!send({AudioOp::MusicFont, 0, 0, 0, 0, raw, 0, 0}))
        delete raw;
}

} // namespace engine::audio
