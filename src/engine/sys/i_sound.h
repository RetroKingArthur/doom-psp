// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
//
// DESCRIPTION:
//	System interface, sound.
//
//-----------------------------------------------------------------------------

#pragma once
#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/sounds.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace engine {


// Init at program start...
// Mix audio on a coprocessor where available (applies at start-up).

void I_InitSound();

// ... update sound buffer and audio device at runtime...


// ... shut down and relase at program termination.
void I_ShutdownSound();

//
//  SFX I/O
//

// Initialize channels?
void I_SetChannels();

// Get raw data lump index for sound descriptor.
int I_GetSfxLumpNum(sfxinfo_t* sfxinfo);

// Starts a sound in a particular sound channel.
int I_StartSound(int id, int vol, int sep, int pitch, int priority);

// Stops a sound channel.
void I_StopSound(int handle);

// Called by S_*() functions
//  to see if a channel is still playing.
// Returns 0 if no longer playing, 1 if playing.
int I_SoundIsPlaying(int handle);

// Updates the volume, separation,
//  and pitch of a sound channel.
void I_UpdateSoundParams(int handle, int vol, int sep, int pitch);

//
//  MUSIC I/O
//

void I_ShutdownMusic();

// The game is being left: nothing plays any more and its sounds are freed;
// the audio device runs on, for the launcher.
void I_UnloadSounds();

// Volume.
void I_SetMusicVolume(int volume);
// Whether a song plays (the renderer's, as of its last block): for the log.
bool I_MusicPlaying();

// A measurement (-audioab): the audio renders silence (true), only taking
// the game's commands, or plays again (false).
void I_SetAudioIdle(bool idle);

// What plays the music, from the settings (snd_music, snd_opl, snd_soundfont)
// and the reverb (snd_reverb...), at once: a SoundFont no longer chosen is
// freed now, the one chosen read (a second or so for a large one).
void I_ApplyMusicSynth();
// A game's memory made (the zone): the SoundFont let go of first (aside),
// so the zone has the free memory in one piece (a font read in the
// launcher sits in the middle of it: 2 MB less on a PSP-1000's 32 MB),
// then read again where there is room for it left (else the OPL plays).
void I_SetSoundFontAside(bool aside);
// A game's: the OPL's instruments (GENMIDI) as snd_opl chooses them, once it
// has changed; a song playing goes on with them.
void I_ApplyMusicBank();
// Where SoundFonts are (WADS/SOUNDFONTS/), and the .sf2 files there; the
// OPL instrument banks there (.op2, GENMIDI files).
std::string I_SoundFontDirectory();
std::vector<std::string> I_SoundFonts();
// The SoundFont built in: its name in capitals ("" none); and whether
// `file` is that one (by name: it is not read, the built-in one plays).
std::string_view I_BuiltinSoundFont();
bool I_IsBuiltinSoundFont(const std::string& file);
std::vector<std::string> I_OplBanks();
// Why the SoundFont chosen does not play ("" when it does, or is not read
// yet): for SETTINGS.
const std::string& I_SoundFontProblem();
// PAUSE game handling.
void I_PauseSong(int handle);
void I_ResumeSong(int handle);
// Registers a song handle to song data.
int I_RegisterSong(void* data, int length);
// Called by anything that wishes to start music.
//  plays a song, and when the song is done,
//  starts playing it again in an endless loop.
// Horrible thing to do, considering.
void I_PlaySong(int handle, int looping);
// Stops a song over 3 seconds.
void I_StopSong(int handle);
// See above (register), then think backwards
void I_UnRegisterSong(int handle);

// The launcher's sound, before any game is loaded: the audio started early
// and left running for the game (I_InitSound keeps it). Songs and sounds
// come as bytes the launcher read from a WAD; a sound's must stay alive
// while it plays. -nosound: none.
bool I_StartLauncherAudio();
// A MUS or MIDI song, voiced with that GENMIDI bank, looping; null song (or
// bank): silence.
void I_PlayLauncherSong(const std::uint8_t* genmidi, std::size_t genmidiLength,
                        const std::uint8_t* song, std::size_t songLength);
// A DMX sound lump, at the effects volume, centred.
void I_PlayLauncherSound(const std::uint8_t* dmx, std::size_t length);
// Silence before the game (its music and sounds take over).
void I_StopLauncherAudio();

} // namespace engine
