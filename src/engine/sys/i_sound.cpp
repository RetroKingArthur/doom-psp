// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sound interface: connects the engine's sound/music requests to the
// portable mixer and music player, which are streamed by platform::Audio.
//
#include "core/a_assets.h"
#include "core/m_memory.h"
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
#include <new>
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

// SETTINGS' OPL (snd_opl): OPL2 and OPL3 with the game's instruments,
// DMXOPL3 (the OPL3 with its own, built in), else a .op2 bank's (on the OPL3).
constexpr const char* kOpl2 = "OPL2";
constexpr const char* kOpl3 = "OPL3";
constexpr const char* kDmxopl3 = "DMXOPL3";
// A .op2 bank chosen, read from WADS/SOUNDFONTS/ (a GENMIDI's size).
constexpr std::size_t kGenmidiBytes = 11908;
std::vector<std::uint8_t> g_fileBank;

std::string soundFontDirectory()
{
    return platform::fileSystem().dataDirectory() + "SOUNDFONTS/";
}

// The instrument bank for the OPL: the one given, or the one chosen in its
// place (DMXOPL3's, or a .op2 file's) if that one is the game's own (a
// mod's is kept: its music was made for it).
void sendBank(const std::uint8_t* own, std::size_t length, bool fromMod)
{
    std::string chosen = M_Settings().snd_opl;
    if (chosen == kOpl2 || chosen == kOpl3)
        chosen.clear(); // (the game's)
    if (!fromMod && chosen == kDmxopl3) {
        g_control->musicBank(kDmxopl3Genmidi, sizeof(kDmxopl3Genmidi));
        return;
    }
    if (!fromMod && !chosen.empty()) {
        std::vector<std::uint8_t> bank(kGenmidiBytes);
        auto file =
            platform::fileSystem().open(soundFontDirectory() + chosen, platform::File::Mode::Read);
        if (file && file->readExact(bank.data(), bank.size()) &&
            std::memcmp(bank.data(), "#OPL_II#", 8) == 0) {
            g_fileBank.swap(bank);
            g_control->musicBank(g_fileBank.data(), g_fileBank.size());
            return;
        }
        I_Printf("I_InitMusic: OPL instruments %s not read: the game's\n", chosen.c_str());
    }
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
    // Every sound now, rather than from disk the first time each plays,
    // where there is memory for them: kept in the zone for good, all of a
    // game's (Legacy of Rust's, a megabyte and more). A zone of a PSP-1000's
    // 32 MB keeps only those played, each read the first time.
    constexpr int kPreloadZone = 20 * 1024 * 1024;
    if (g_audioRunning && Z_ZoneSize() >= kPreloadZone)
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

void I_ApplyMusicBank()
{
    I_InitMusic();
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
    return soundFontDirectory();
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

namespace {
// The files in WADS/SOUNDFONTS/ ending in `extension`, by name.
std::vector<std::string> soundFiles(const char* extension)
{
    std::vector<std::string> names;
    for (const std::string& name : platform::fileSystem().list(I_SoundFontDirectory())) {
        const std::size_t dot = name.rfind('.');
        if (dot != std::string::npos && sameText(name.substr(dot), extension))
            names.push_back(name);
    }
    std::sort(names.begin(), names.end(), lessText);
    return names;
}
} // namespace

std::vector<std::string> I_SoundFonts()
{
    return soundFiles(".sf2");
}

// The SoundFont built in (core/a_assets: the PSP's, cmake/Assets.cmake),
// SETTINGS calling it by its file's name in capitals.
#ifndef BUILTIN_SOUNDFONT_NAME
#define BUILTIN_SOUNDFONT_NAME ""
#endif

std::string_view I_BuiltinSoundFont()
{
    return assets::builtin("soundfont.sf2") ? BUILTIN_SOUNDFONT_NAME : "";
}

bool I_IsBuiltinSoundFont(const std::string& file)
{
    const std::string name{I_BuiltinSoundFont()};
    return !name.empty() && file.size() == name.size() + 4 && // (".sf2")
           std::equal(name.begin(), name.end(), file.begin(), [](char a, char b) {
               return std::toupper(static_cast<unsigned char>(a)) ==
                      std::toupper(static_cast<unsigned char>(b));
           });
}

std::vector<std::string> I_OplBanks()
{
    return soundFiles(".op2");
}

namespace {
// Why the SoundFont last read does not play ("" it does, or none was read),
// and its name (not read again for nothing: a second or so each time).
std::string g_soundFontProblem;
std::string g_soundFontTried;
bool g_soundFontAside = false; // (I_SetSoundFontAside)
// The memory saver let the SoundFont go: the OPL plays this game's music
// (the next game reads it again).
bool g_soundFontSaved = false;
PER_GAME(g_soundFontSaved);
bool g_applyingSynth = false; // (I_ApplyMusicSynth running)

// The SoundFont the settings choose: a file's name, "*" the one built in,
// "" none (the OPL plays).
std::string chosenSoundFont()
{
    const Settings& set = M_Settings();
    if (set.snd_music != 1 || g_soundFontAside || g_soundFontSaved)
        return "";
    std::string chosen = set.snd_soundfont;
    if (!chosen.empty() && !I_IsBuiltinSoundFont(chosen))
        return chosen;
    return I_BuiltinSoundFont().empty() ? "" : "*";
}

// Reads `name` (none loaded: g_soundFontName empty), the renderer's.
void loadSoundFont(const std::string& name)
{
    const MemScope owner(MemOwner::Audio);
    const std::uint64_t start = platform::system().microseconds();
    std::unique_ptr<audio::SoundFontSynth> font = std::make_unique<audio::SoundFontSynth>();
    g_soundFontTried = name;
    g_soundFontProblem.clear();
    if (name == "*") {
        const assets::Bytes builtIn = assets::builtin("soundfont.sf2");
        if (!font->loadInPlace(builtIn.data, builtIn.size, g_outputRate)) {
            g_soundFontProblem = font->outOfMemory() ? "NO MEMORY LEFT FOR IT IN THIS GAME"
                                                     : "THE ONE BUILT IN DID NOT LOAD";
            font.reset();
        }
    } else {
        auto file =
            platform::fileSystem().open(I_SoundFontDirectory() + name, platform::File::Mode::Read);
        if (!file || !font->load(*file, g_outputRate)) {
            g_soundFontProblem = !file                 ? "IT IS NOT THERE"
                                 : font->outOfMemory() ? "TOO BIG FOR THIS PSP'S MEMORY"
                                                       : "NOT A SOUNDFONT THE GAME READS";
            font.reset();
        }
    }
    const auto ms = static_cast<unsigned>((platform::system().microseconds() - start) / 1000);
    if (font)
        I_Printf("SoundFont: %s read, %u KB, in %u ms\n",
                 name == "*" ? ("the one built in, " + std::string(I_BuiltinSoundFont())).c_str()
                             : name.c_str(),
                 static_cast<unsigned>(font->bytes() / 1024), ms);
    else
        I_Printf("SoundFont: %s not read: %s\n", name.c_str(), g_soundFontProblem.c_str());
    g_soundFontName = font ? name : "";
    g_control->musicFont(std::move(font));
}

// The music's synthesizer and the reverb, from the settings: at once.
void applySynth()
{
    using Synth = audio::MusicPlayer::Synth;
    const Settings& set = M_Settings();
    // (DMXOPL3's and a .op2 bank's instruments: on the OPL3. No SoundFont
    // loaded: the OPL plays, never silence.)
    const bool opl3 = std::string(set.snd_opl) != kOpl2;
    const bool onFont = set.snd_music == 1 && !g_soundFontName.empty();
    g_control->musicSynth(onFont ? Synth::SoundFont : opl3 ? Synth::Opl3 : Synth::Opl2);
    g_control->reverb(set.snd_reverb, set.snd_reverb_amount, set.snd_reverb_room,
                      set.snd_reverb_bright);
}
} // namespace

const std::string& I_SoundFontProblem()
{
    static const std::string none;
    static const std::string saved = "LET GO: THIS GAME NEEDED THE MEMORY";
    if (g_soundFontSaved)
        return saved;
    return g_soundFontTried == chosenSoundFont() ? g_soundFontProblem : none;
}

void I_ApplyMusicSynth()
{
    if (!g_audioRunning)
        return;
    g_applyingSynth = true;
    struct Done
    {
        ~Done() { g_applyingSynth = false; }
    } const done;
    const std::string name = chosenSoundFont();
    if (name != g_soundFontName && (name.empty() || name != g_soundFontTried)) {
        // The one before freed first, all of it (the renderer lets go of it:
        // sync), then the next read. Its samples' memory goes to the next
        // one's if that is read from a file too; else back to the heap.
        if (!g_soundFontName.empty()) {
            I_Printf("SoundFont: %s let go\n", g_soundFontName.c_str());
            g_control->musicFont(nullptr);
            if (!g_control->sync())
                I_Printf("SoundFont: not let go of yet: freed later\n");
            g_soundFontName.clear();
        }
        g_soundFontTried.clear();
        if (name.empty() || name == "*")
            audio::SoundFontSynth::releaseKept();
        if (!name.empty())
            loadSoundFont(name);
    }
    applySynth();
}

namespace {
// A memory saver (Z_AddRelief), when the zone is full: the SoundFont let go
// (its samples' memory back to the heap, the zone grows into it), the OPL
// playing the music until the game is left.
bool relieveSoundFont()
{
    if (!g_audioRunning || g_soundFontName.empty() || g_applyingSynth)
        return false;
    I_Printf("memory saver: the SoundFont %s let go, the OPL plays the music\n",
             g_soundFontName.c_str());
    g_soundFontSaved = true;
    I_ApplyMusicSynth();
    return true;
}
} // namespace

void I_SetSoundFontAside(bool aside)
{
    Z_AddRelief(10, relieveSoundFont); // (once: as a game's zone is made)
    g_soundFontAside = aside;
    I_ApplyMusicSynth();
}

bool I_MusicPlaying()
{
    return g_audioRunning && g_control->musicPlaying();
}

void I_SetAudioIdle(bool idle)
{
    if (g_audioRunning)
        g_control->idle(idle);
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

namespace {

// A song converted (thousands of events), or null: not a song, or (a big
// one, a 32 MB PSP's memory short) no room for it, said in the log; the
// game goes on without it.
MusicPlayer::ScorePtr convertSong(const std::uint8_t* data, std::size_t length)
{
    try {
        return g_converter.convert(data, length);
    } catch (const std::bad_alloc&) {
        I_Printf("music: not enough memory for a song of %zu bytes: none plays\n", length);
        return nullptr;
    }
}

} // namespace

int I_RegisterSong(void* data, int length)
{
    const MemScope owner(MemOwner::Audio);
    // Converted here, then the renderer's.
    auto score =
        convertSong(static_cast<const std::uint8_t*>(data), static_cast<std::size_t>(length));
    const int handle = score ? 1 : 0;
    // (For the log: a song that will not play says why.)
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    if (!score)
        I_Printf("music: a song of %d bytes not read (it begins %02x %02x %02x %02x): none plays\n",
                 length, length > 0 ? bytes[0] : 0, length > 1 ? bytes[1] : 0,
                 length > 2 ? bytes[2] : 0, length > 3 ? bytes[3] : 0);
    else
        I_Printf("music: %u events (%d bytes)%s\n",
                 static_cast<unsigned>(MusicPlayer::events(*score)), length,
                 g_audioRunning ? "" : ", no audio");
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
    auto score = convertSong(song, songLength);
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
