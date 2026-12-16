// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sound interface: connects the engine's sound/music requests to the
// portable mixer and music player, which are streamed by platform::Audio.
//
#include "sys/i_sound.h"
#include "core/per_game.h"

#include "dmxopl3.h"
#include "sound/audio/AudioControl.h"
#include "sound/audio/AudioRenderer.h"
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

using engine::audio::AudioControl;
using engine::audio::AudioRenderer;
using engine::audio::AudioShared;
using engine::audio::decodeSoundLump;
using engine::audio::MusicPlayer;
using engine::audio::SoundSample;

// The output's rate: the platform's (asked once the device is first started).
int g_outputRate = 44100;

// The renderer (the mixer and the music: the platform's AudioSource) and
// the game's way to it; made as the device starts, kept for the program's
// life. Nothing else touches the renderer: commands go through g_control.
AudioRenderer* g_renderer = nullptr;
AudioControl* g_control = nullptr;
// For converting scores, on the game's side (MusicPlayer::convert: the
// output rate only).
MusicPlayer g_converter;
bool g_audioRunning = false;

// SETTINGS' MUSIC PLAYED ON (snd_synth): DMXOPL3, the OPL3 with its
// instruments.
constexpr int kSynthDmxopl3 = 3;

// The instrument bank for the OPL: the one given, or DMXOPL3's if chosen
// and that one is the game's own (a mod's is kept: its music was made for it).
void sendBank(const std::uint8_t* own, std::size_t length, bool fromMod)
{
    if (M_Settings().snd_synth == kSynthDmxopl3 && !fromMod)
        g_control->musicBank(kDmxopl3Genmidi, sizeof(kDmxopl3Genmidi));
    else
        g_control->musicBank(own, length);
}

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
        // (Read by the renderer, maybe on a CPU of its own: past this cache.)
        if (g_samples[id].data)
            platform::audio().publish(g_samples[id].data, g_samples[id].length);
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
    platform::Audio& audio = platform::audio();
    g_outputRate = audio.preferredSampleRate();
    if (!g_renderer) {
        auto* shared = new (audio.sharedMemory(sizeof(AudioShared))) AudioShared{};
        g_renderer = new AudioRenderer(*shared, audio);
        g_control = new AudioControl(*shared, audio, &platform::system());
    }
    g_renderer->setOutputRate(g_outputRate);
    g_converter.setOutputRate(g_outputRate);
    // Mixing and music synthesis on a coprocessor when there is one (the
    // PSP's Media Engine); the backend falls back to its own thread.
    // -nomediaengine: emulators that cannot run it (automated tests).
    platform::audio().setUseCoprocessor(!M_CheckParm("-nomediaengine"));
    g_audioRunning = audio.start(*g_renderer, g_outputRate);
    if (g_audioRunning)
        I_ApplyMusicSynth();
    return g_audioRunning;
}

void I_InitSound()
{
    if (M_CheckParm("-nosound"))
        return;

    startDevice();
    I_InitMusic();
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
    if (g_audioRunning) {
        g_control->musicUnload();
        g_control->musicBank(nullptr, 0);
        g_control->stopAllSounds();
        g_control->sync(); // (then nothing reads the sounds freed below)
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
    return g_control->startSound(id, sample, toMixerVolume(vol), sep);
}

void I_StopSound(int handle)
{
    if (!g_audioRunning)
        return;
    g_control->stopSound(handle);
}

int I_SoundIsPlaying(int handle)
{
    if (!g_audioRunning)
        return 0;
    return g_control->isPlaying(handle) ? 1 : 0;
}

void I_UpdateSoundParams(int handle, int vol, int sep, int /*pitch*/)
{
    if (!g_audioRunning)
        return;
    g_control->updateSound(handle, toMixerVolume(vol), sep);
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
    if (!g_audioRunning)
        return;
    const auto* bank = W_CacheLumpNumAs<const std::uint8_t>(lump, PU_STATIC);
    // (Not the IWAD's, the first file: a mod's.)
    sendBank(bank, static_cast<std::size_t>(W_LumpLength(lump)), lumpinfo[lump].source != 0);
}

void I_ShutdownMusic()
{
    if (!g_audioRunning)
        return;
    g_control->musicStop();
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
    if (!g_audioRunning)
        return;
    if (name != g_soundFontName) {
        // Read here (a megabyte or more from the Memory Stick), then the
        // renderer's; the one before comes back to be freed.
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
        g_control->musicFont(std::move(font));
    }
    g_control->musicOplFast(M_Settings().snd_oplfast != 0);
    g_control->musicSynth(choice == 1 || choice == kSynthDmxopl3 ? Synth::Opl3
                          : choice == 2                          ? Synth::SoundFont
                                                                 : Synth::Opl2);
}

void I_SetMusicVolume(int volume)
{
    if (g_audioRunning)
        g_control->musicVolume(std::clamp(volume, 0, 15));
}

void I_PauseSong(int /*handle*/)
{
    if (g_audioRunning)
        g_control->musicPause(true);
}

void I_ResumeSong(int /*handle*/)
{
    if (g_audioRunning)
        g_control->musicPause(false);
}

int I_RegisterSong(void* data, int length)
{
    // Converted here (thousands of events), then the renderer's.
    auto score = g_converter.convert(static_cast<const std::uint8_t*>(data),
                                     static_cast<std::size_t>(length));
    const int handle = score ? 1 : 0;
    if (g_audioRunning)
        g_control->musicScore(std::move(score));
    return handle;
}

void I_PlaySong(int handle, int looping)
{
    if (!handle || !g_audioRunning)
        return;
    g_control->musicPlay(looping != 0);
}

void I_StopSong(int /*handle*/)
{
    if (g_audioRunning)
        g_control->musicStop();
}

void I_UnRegisterSong(int /*handle*/)
{
    if (g_audioRunning)
        g_control->musicUnload();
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
    g_control->musicStop();
    g_control->musicUnload();
    if (!song || !genmidi)
        return;
    // Converted here (see I_RegisterSong).
    auto score = g_converter.convert(song, songLength);
    const bool any = score != nullptr;
    sendBank(genmidi, genmidiLength, false); // (the launcher's songs: the games' own)
    g_control->musicVolume(std::clamp(M_Settings().snd_MusicVolume, 0, 15));
    g_control->musicScore(std::move(score));
    if (any)
        g_control->musicPlay(true);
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
    platform::audio().publish(sample.data, sample.length); // (the launcher's, read by the renderer)
    const int handle =
        g_control->startSound(0, sample, toMixerVolume(M_Settings().snd_SfxVolume), 128);
    g_launcherVoices.push_back(handle);
    if (g_launcherVoices.size() > 16)
        g_launcherVoices.erase(g_launcherVoices.begin());
}

void I_StopLauncherAudio()
{
    if (!g_audioRunning)
        return;
    g_control->musicStop();
    g_control->musicUnload();
    for (int handle : g_launcherVoices)
        g_control->stopSound(handle);
    std::vector<int>().swap(g_launcherVoices); // (nothing of it stays in memory)
    g_control->sync(); // (the launcher's sounds and song: then it may free them)
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_converted, g_sampleLoaded, g_launcherVoices, g_samples);

} // namespace engine
