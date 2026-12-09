// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sound interface: connects the engine's sound/music requests to the
// portable mixer and music player, which are streamed by platform::Audio.
//
#include "sys/i_sound.h"

#include "sound/audio/MusicPlayer.h"
#include "sound/audio/SoundMixer.h"
#include "sys/i_system.h"
#include "core/m_argv.h"
#include "wad/w_wad.h"
#include "core/z_zone.h"

#include "platform/Platform.h"
#include "game/m_settings.h"

#include <algorithm>
#include <array>
#include <vector>
#include <cstdio>
#include <cstring>

namespace engine {


// File-private functions used before their definition.
static void I_InitMusic();

namespace {

using engine::audio::MusicPlayer;
using engine::audio::SoundMixer;
using engine::audio::SoundSample;

constexpr int kOutputRate = 44100;

SoundMixer g_mixer;
MusicPlayer g_music;
bool g_audioRunning = false;

// Decoded sound lumps, loaded on first use and kept for the session
// (the whole set is ~1.5 MB for Doom II).
std::vector<SoundSample> g_samples;
std::vector<bool> g_sampleLoaded;

// The engine works with volumes 0..15 (menu slider steps); the mixer
// expects 0..127, which is what DMX received on DOS.
int toMixerVolume(int vol)
{
    return std::clamp(vol * 8, 0, 127);
}

// Parses a DMX sound lump: u16 format(3), u16 rate, u32 length, then
// 16 pad bytes, the samples and 16 pad bytes (pads excluded here).
// A DMX sound lump's samples (a view of `data`); empty if it is not one.
SoundSample decodeDmx(const byte* data, int size)
{
    SoundSample sample;
    if (size < 8 || (data[0] | (data[1] << 8)) != 3)
        return sample;

    const std::uint32_t rate = data[2] | (data[3] << 8);
    std::uint32_t length =
        data[4] | (data[5] << 8) | (data[6] << 16) | (static_cast<std::uint32_t>(data[7]) << 24);
    length = std::min<std::uint32_t>(length, static_cast<std::uint32_t>(size - 8));

    const byte* pcm = data + 8;
    // Strip the 16-byte DMX padding when present.
    if (length > 32) {
        pcm += 16;
        length -= 32;
    }
    sample.data = pcm;
    sample.length = length;
    sample.rate = rate ? rate : 11025;
    return sample;
}

SoundSample loadSample(int id)
{
    sfxinfo_t* sfx = &S_sfx[id];
    if (sfx->link)
        sfx = sfx->link;
    const int lump = I_GetSfxLumpNum(sfx);
    if (lump < 0)
        return {};
    return decodeDmx(W_CacheLumpNumAs<const byte>(lump, PU_STATIC), W_LumpLength(lump));
}

const SoundSample& sampleFor(int id)
{
    if (g_samples.size() < static_cast<std::size_t>(numsfx)) {
        g_samples.resize(static_cast<std::size_t>(numsfx));
        g_sampleLoaded.resize(static_cast<std::size_t>(numsfx));
    }
    if (!g_sampleLoaded[id]) {
        g_samples[id] = loadSample(id);
        g_sampleLoaded[id] = true;
    }
    return g_samples[id];
}

} // namespace


// The audio device started with the mixer (and the music on it), once:
// by the launcher, or by I_InitSound.
static bool startDevice()
{
    if (g_audioRunning)
        return true;
    g_mixer.setOutputRate(kOutputRate);
    g_music.setOutputRate(kOutputRate);
    g_mixer.setMusicSource(&g_music);
    // Mixing and music synthesis on a coprocessor when there is one (the
    // PSP's Media Engine); the backend falls back to its own thread.
    // -nomediaengine: emulators that cannot run it (automated tests).
    platform::audio().setUseCoprocessor(!M_CheckParm("-nomediaengine"));
    g_audioRunning = platform::audio().start(g_mixer, kOutputRate);
    return g_audioRunning;
}

void I_InitSound()
{
    if (M_CheckParm("-nosound"))
        return;

    I_InitMusic();
    startDevice();
    // Every sound now, rather than from disk the first time each plays.
    if (g_audioRunning)
        for (int id = 1; id < numsfx; ++id)
            sampleFor(id);
    I_Printf(g_audioRunning ? "I_InitSound: audio started at %d Hz\n"
                            : "I_InitSound: no audio device (%d Hz)\n",
             kOutputRate);
}

void I_ShutdownSound()
{
    if (g_audioRunning) {
        platform::audio().stop();
        g_audioRunning = false;
    }
}

void I_SetChannels() {}

int I_GetSfxLumpNum(sfxinfo_t* sfx)
{
    if (sfx->link)
        sfx = sfx->link;
    if (!sfx->name)
        return -1; // a patch's sound slot with no name given
    char name[16];
    std::snprintf(name, sizeof(name), "ds%s", sfx->name);
    return W_CheckNumForName(name);
}

int I_StartSound(int id, int vol, int sep, int pitch, int /*priority*/)
{
    if (!g_audioRunning || id <= 0 || id >= numsfx)
        return 0;
    const SoundSample& sample = sampleFor(id);
    platform::AudioLock lock(platform::audio());
    return g_mixer.start(id, sample, toMixerVolume(vol), sep, pitch);
}

void I_StopSound(int handle)
{
    if (!g_audioRunning)
        return;
    platform::AudioLock lock(platform::audio());
    g_mixer.stop(handle);
}

int I_SoundIsPlaying(int handle)
{
    if (!g_audioRunning)
        return 0;
    platform::AudioLock lock(platform::audio());
    return g_mixer.isPlaying(handle) ? 1 : 0;
}

void I_UpdateSoundParams(int handle, int vol, int sep, int pitch)
{
    if (!g_audioRunning)
        return;
    platform::AudioLock lock(platform::audio());
    g_mixer.update(handle, toMixerVolume(vol), sep, pitch);
}

//
// Music
//

static void I_InitMusic()
{
    // OPL instrument patches used by the FM synthesizer.
    const int lump = W_CheckNumForName("GENMIDI");
    if (lump < 0) {
        I_Printf("I_InitMusic: no GENMIDI lump, music disabled\n");
        return;
    }
    const auto* bank = W_CacheLumpNumAs<const std::uint8_t>(lump, PU_STATIC);
    platform::AudioLock lock(platform::audio());
    g_music.setInstrumentBank(bank, static_cast<std::size_t>(W_LumpLength(lump)));
}

void I_ShutdownMusic()
{
    if (!g_audioRunning)
        return;
    platform::AudioLock lock(platform::audio());
    g_music.stop();
}

void I_SetMusicVolume(int volume)
{
    platform::AudioLock lock(platform::audio());
    g_music.setVolume(std::clamp(volume, 0, 15));
}

void I_PauseSong(int /*handle*/)
{
    platform::AudioLock lock(platform::audio());
    g_music.pause(true);
}

void I_ResumeSong(int /*handle*/)
{
    platform::AudioLock lock(platform::audio());
    g_music.pause(false);
}

int I_RegisterSong(void* data, int length)
{
    // Converted without the lock: the Media Engine waited out the whole
    // conversion of a level's song, and the audio thread gave up on it.
    auto score =
        g_music.convert(static_cast<const std::uint8_t*>(data), static_cast<std::size_t>(length));
    platform::AudioLock lock(platform::audio());
    return g_music.install(std::move(score)) ? 1 : 0;
}

void I_PlaySong(int handle, int looping)
{
    if (!handle)
        return;
    platform::AudioLock lock(platform::audio());
    g_music.play(looping != 0);
}

void I_StopSong(int /*handle*/)
{
    platform::AudioLock lock(platform::audio());
    g_music.stop();
}

void I_UnRegisterSong(int /*handle*/)
{
    platform::AudioLock lock(platform::audio());
    g_music.unload();
}

//
// The launcher's sound
//

namespace {
std::vector<int> g_launcherVoices; // (stopped before the game)
} // namespace

bool I_StartLauncherAudio()
{
    if (M_CheckParm("-nosound"))
        return false;
    return startDevice();
}

void I_PlayLauncherSong(const std::uint8_t* genmidi, std::size_t genmidiLength,
                        const std::uint8_t* song, std::size_t songLength)
{
    if (!g_audioRunning)
        return;
    {
        platform::AudioLock lock(platform::audio());
        g_music.stop();
        g_music.unload();
    }
    if (!song || !genmidi)
        return;
    // Converted without the lock (see I_RegisterSong).
    auto score = g_music.convert(song, songLength);
    platform::AudioLock lock(platform::audio());
    g_music.setInstrumentBank(genmidi, genmidiLength);
    g_music.setVolume(std::clamp(M_Settings().snd_MusicVolume, 0, 15));
    if (g_music.install(std::move(score)))
        g_music.play(true);
}

void I_PlayLauncherSound(const std::uint8_t* dmx, std::size_t length)
{
    if (!g_audioRunning || !dmx)
        return;
    const SoundSample sample = decodeDmx(dmx, static_cast<int>(length));
    if (!sample.data)
        return;
    platform::AudioLock lock(platform::audio());
    const int handle =
        g_mixer.start(0, sample, toMixerVolume(M_Settings().snd_SfxVolume), 128, 128);
    g_launcherVoices.push_back(handle);
    if (g_launcherVoices.size() > 16)
        g_launcherVoices.erase(g_launcherVoices.begin());
}

void I_StopLauncherAudio()
{
    if (!g_audioRunning)
        return;
    platform::AudioLock lock(platform::audio());
    g_music.stop();
    g_music.unload();
    for (int handle : g_launcherVoices)
        g_mixer.stop(handle);
    g_launcherVoices.clear();
}

} // namespace engine
