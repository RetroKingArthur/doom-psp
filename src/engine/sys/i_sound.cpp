// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sound interface: connects the engine's sound/music requests to the
// portable mixer and music player, which are streamed by platform::Audio.
//
#include "sys/i_sound.h"
#include "core/per_game.h"

#include "sound/audio/MusicPlayer.h"
#include "sound/audio/SoundFontSynth.h"
#include "sound/audio/SoundLump.h"
#include "sound/audio/SoundMixer.h"
#include "sys/i_system.h"
#include "core/m_argv.h"
#include "wad/w_wad.h"
#include "core/z_zone.h"

#include "platform/Platform.h"
#include "game/m_settings.h"

#include <algorithm>
#include <cctype>
#include <array>
#include <memory>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>

namespace engine {


// File-private functions used before their definition.
static void I_InitMusic();

namespace {

using engine::audio::decodeSoundLump;
using engine::audio::MusicPlayer;
using engine::audio::SoundMixer;
using engine::audio::SoundSample;

// The output's rate: the platform's (asked once the device is first started).
int g_outputRate = 44100;

SoundMixer g_mixer;
MusicPlayer g_music;
bool g_audioRunning = false;

// Decoded sound lumps, loaded on first use and kept for the session
// (the whole set is ~1.5 MB for Doom II).
std::vector<SoundSample> g_samples;
std::vector<bool> g_sampleLoaded;
// A WAV sound's samples as the mixer plays them (converted), by id; DMX
// sounds play from their lumps.
std::vector<std::vector<std::uint8_t>> g_converted;

// The engine works with volumes 0..15 (menu slider steps); the mixer
// expects 0..127, which is what DMX received on DOS.
int toMixerVolume(int vol)
{
    return std::clamp(vol * 8, 0, 127);
}

SoundSample loadSample(int id)
{
    sfxinfo_t* sfx = &S_sfx[id];
    if (sfx->link)
        sfx = sfx->link;
    const int lump = I_GetSfxLumpNum(sfx);
    if (lump < 0)
        return {};
    return decodeSoundLump(W_CacheLumpNumAs<const byte>(lump, PU_STATIC),
                           static_cast<std::size_t>(W_LumpLength(lump)), g_converted[id]);
}

const SoundSample& sampleFor(int id)
{
    if (g_samples.size() < static_cast<std::size_t>(numsfx)) {
        g_samples.resize(static_cast<std::size_t>(numsfx));
        g_sampleLoaded.resize(static_cast<std::size_t>(numsfx));
        g_converted.resize(static_cast<std::size_t>(numsfx));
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
    g_outputRate = platform::audio().preferredSampleRate();
    g_mixer.setOutputRate(g_outputRate);
    g_music.setOutputRate(g_outputRate);
    g_mixer.setMusicSource(&g_music);
    // Mixing and music synthesis on a coprocessor when there is one (the
    // PSP's Media Engine); the backend falls back to its own thread.
    // -nomediaengine: emulators that cannot run it (automated tests).
    platform::audio().setUseCoprocessor(!M_CheckParm("-nomediaengine"));
    g_audioRunning = platform::audio().start(g_mixer, g_outputRate);
    if (g_audioRunning)
        I_ApplyMusicSynth();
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
             g_outputRate);
}

void I_ShutdownSound()
{
    if (g_audioRunning) {
        platform::audio().stop();
        g_audioRunning = false;
    }
}

void I_UnloadSounds()
{
    {
        platform::AudioLock lock(platform::audio());
        g_music.unload();
        g_music.setInstrumentBank(nullptr, 0);
        g_mixer.stopAll();
    }
    // (Freed with the game's variables: nothing reads them now.)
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

// Each sound plays at its own pitch, as Doom did from 1.4 on: the pitch
// S_StartSound varies at random (as 1.2 did, and Doom's source still does)
// is not used. (The random numbers are drawn all the same: nothing else
// that uses them changes.)
int I_StartSound(int id, int vol, int sep, int /*pitch*/, int /*priority*/)
{
    if (!g_audioRunning || id <= 0 || id >= numsfx)
        return 0;
    const SoundSample& sample = sampleFor(id);
    platform::AudioLock lock(platform::audio());
    return g_mixer.start(id, sample, toMixerVolume(vol), sep);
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

void I_UpdateSoundParams(int handle, int vol, int sep, int /*pitch*/)
{
    if (!g_audioRunning)
        return;
    platform::AudioLock lock(platform::audio());
    g_mixer.update(handle, toMixerVolume(vol), sep);
}

//
// Music
//

static void I_InitMusic()
{
    // The OPL instrument patches the music driver plays.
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

namespace {
// The SoundFont loaded (its file's name; "" none).
std::string g_soundFontName;
} // namespace

std::string I_SoundFontDirectory()
{
    return platform::fileSystem().dataDirectory() + "SOUNDFONTS/";
}

namespace {
// Case-blind, for file names (the C library's own is POSIX only).
char lowered(char c)
{
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
bool sameText(const std::string& a, const char* b)
{
    std::size_t i = 0;
    for (; i < a.size() && b[i]; ++i)
        if (lowered(a[i]) != lowered(b[i]))
            return false;
    return i == a.size() && !b[i];
}
bool lessText(const std::string& a, const std::string& b)
{
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                        [](char x, char y) { return lowered(x) < lowered(y); });
}
} // namespace

std::vector<std::string> I_SoundFonts()
{
    std::vector<std::string> names;
    for (const std::string& name : platform::fileSystem().list(I_SoundFontDirectory())) {
        const std::size_t dot = name.rfind('.');
        if (dot != std::string::npos && sameText(name.substr(dot), ".sf2"))
            names.push_back(name);
    }
    std::sort(names.begin(), names.end(), lessText);
    return names;
}

void I_ApplyMusicSynth()
{
    using Synth = audio::MusicPlayer::Synth;
    const int choice = M_Settings().snd_synth;
    const std::string name = choice == 2 ? M_Settings().snd_soundfont : "";
    std::unique_ptr<audio::SoundFontSynth> old;
    if (name != g_soundFontName) {
        // Read without the lock (a megabyte or more from the Memory Stick);
        // the one before freed after it (with no lock either).
        std::unique_ptr<audio::SoundFontSynth> font;
        if (!name.empty()) {
            font = std::make_unique<audio::SoundFontSynth>();
            auto file = platform::fileSystem().open(I_SoundFontDirectory() + name,
                                                    platform::File::Mode::Read);
            if (!file || !font->load(*file, g_outputRate)) {
                I_Printf("I_ApplyMusicSynth: SoundFont %s not loaded (%s)\n", name.c_str(),
                         file ? "not one, or no memory for it" : "no such file");
                font.reset();
            } else {
                I_Printf("I_ApplyMusicSynth: SoundFont %s, %u KB\n", name.c_str(),
                         static_cast<unsigned>(font->bytes() / 1024));
            }
        }
        g_soundFontName = font ? name : "";
        platform::AudioLock lock(platform::audio());
        old = g_music.setSoundFont(std::move(font));
    }
    platform::AudioLock lock(platform::audio());
    g_music.setSynth(choice == 1 ? Synth::Opl3 : choice == 2 ? Synth::SoundFont : Synth::Opl2);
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
    // (The game's own sounds, DMX: one converted from WAV would need
    // keeping while it plays.)
    std::vector<std::uint8_t> converted;
    const SoundSample sample = decodeSoundLump(dmx, length, converted);
    if (!sample.data || !converted.empty())
        return;
    platform::AudioLock lock(platform::audio());
    const int handle = g_mixer.start(0, sample, toMixerVolume(M_Settings().snd_SfxVolume), 128);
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
    std::vector<int>().swap(g_launcherVoices); // (nothing of it stays in memory)
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_converted, g_sampleLoaded, g_launcherVoices, g_samples);

} // namespace engine
