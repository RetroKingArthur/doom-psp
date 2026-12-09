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
// DESCRIPTION:
//	The not so system specific sound interface.
//
//-----------------------------------------------------------------------------


#pragma once

#include "core/m_fixed.h"

#include <cstddef>

namespace engine {


struct mobj_t;
struct degenmobj_t;

// Where a sound comes from: a map object, a sector's sound origin, or
// nowhere (null: full volume, centred). Channels compare sources by
// identity, so restarting a sound from the same source replaces it.
class SoundSource
{
public:
    SoundSource() = default;
    SoundSource(std::nullptr_t) {}
    SoundSource(const mobj_t* mobj) : mobj_(mobj) {}
    SoundSource(const degenmobj_t* point) : point_(point) {}

    explicit operator bool() const { return mobj_ || point_; }
    bool operator==(const SoundSource& other) const
    {
        return mobj_ == other.mobj_ && point_ == other.point_;
    }
    bool operator!=(const SoundSource& other) const { return !(*this == other); }

    // Map position; only valid when the source is not null.
    fixed_t x() const;
    fixed_t y() const;

private:
    const mobj_t* mobj_ = nullptr;
    const degenmobj_t* point_ = nullptr;
};
//
// Initializes sound stuff, including volume
// Sets channels, SFX and music volume,
//  allocates channel buffer, sets S_sfx lookup.
//
void S_Init(int sfxVolume, int musicVolume);


//
// Per level startup code.
// Kills playing sounds at start of level,
//  determines music if any, changes music.
//
void S_Start();


//
// Start sound for thing at <origin>
//  using <sound_id> from sounds.h
//
void S_StartSound(SoundSource origin, int sound_id);


// Will start a sound at a given volume.


// Stop sound for thing at <origin>
void S_StopSound(SoundSource origin);


// Start music using <music_id> from sounds.h
void S_StartMusic(int music_id);

// Start music using <music_id> from sounds.h,
//  and set whether looping
void S_ChangeMusic(int music_id, int looping);

// Plays a music lump by name (UMAPINFO's music); false if there is none.
bool S_ChangeMusicLump(const char* lump, int looping);

// The level's own music (the original game's for the map, or UMAPINFO's).
void S_StartLevelMusic();
// ID24's music changers: a track in place of the level's (false if the
// lump is none), back to the level's, and the one put on ("" for none:
// saved games keep it).
bool S_ChangeLevelMusic(const char* lump, bool looping);
void S_ResetLevelMusic();
const char* S_LevelMusicChange(bool& looping);

// Stops the music fer sure.


// Stop and resume music, during game PAUSE.
void S_PauseSound();
void S_ResumeSound();


//
// Updates music & sounds
//
void S_UpdateSounds(const mobj_t* listener);

void S_SetMusicVolume(int volume);
void S_SetSfxVolume(int volume);


} // namespace engine
