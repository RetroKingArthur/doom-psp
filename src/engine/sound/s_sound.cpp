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
// $Log:$
//
// DESCRIPTION:  none
//
//-----------------------------------------------------------------------------


#include <cstdio>
#include <cstdlib>

#include "sys/i_system.h"
#include "core/per_game.h"
#include "sys/i_sound.h"
#include "core/sounds.h"
#include "sound/s_sound.h"

#include "core/z_zone.h"
#include "core/m_random.h"
#include "wad/w_wad.h"

#include "core/doomdef.h"
#include "play/p_play.h"
#include "render/r_local.h"

#include "core/doomstat.h"
#include "game/m_settings.h"
#include "game/g_session.h"
#include "game/g_mapinfo.h"

namespace engine {


// File-private functions used before their definition.
static void S_StopMusic();
static void S_StartSoundAtVolume(SoundSource origin, int sound_id, int volume);


// when to clip out sounds
// Does not fit the large outdoor areas.
constexpr auto S_CLIPPING_DIST = (1200 * 0x10000);

// Distance tp origin when sounds should be maxed out.
// This should relate to movement clipping resolution
// (see BLOCKMAP handling).
// Originally: (200*0x10000).
constexpr auto S_CLOSE_DIST = (160 * 0x10000);


constexpr auto S_ATTENUATOR = ((S_CLIPPING_DIST - S_CLOSE_DIST) >> FRACBITS);

constexpr auto NORM_PITCH = 128;
constexpr auto NORM_PRIORITY = 64;
constexpr auto NORM_SEP = 128;

constexpr auto S_STEREO_SWING = (96 * 0x10000);

// percent attenuation from front to back


// Current music/sfx card - index useless
//  w/o a reference LUT in a sound module.
// Config file? Same disclaimer as above.


struct channel_t
{
    // sound information (if null, channel avail.)
    sfxinfo_t* sfxinfo;

    // origin of sound
    SoundSource origin;

    // handle of the sound being played
    int handle;
};


// the set of channels available
static channel_t* channels;

// These are not used, but should be (menu).
// Maximum volume of a sound effect.
// Internal default is max out of 0-15.

// Maximum volume of music. Useless so far.


// whether songs are mus_paused
static boolean mus_paused;

// music currently being played
static musicinfo_t* mus_playing = nullptr;

// following is set
//  by the defaults code in M_misc:
// number of channels available

static int nextcleanup;


//
// Internals.
//
static int S_getChannel(SoundSource origin, sfxinfo_t* sfxinfo);


static int S_AdjustSoundParams(const mobj_t* listener, SoundSource source, int* vol, int* sep,
                               int* pitch);

static void S_StopChannel(int cnum);


//
// Initializes sound stuff, including volume
// Sets channels, SFX and music volume,
//  allocates channel buffer, sets S_sfx lookup.
//
void S_Init(int sfxVolume, int musicVolume)
{
    int i;

    I_Printf("S_Init: default sfx volume %d\n", sfxVolume);

    // Whatever these did with DMX, these are rather dummies now.
    I_SetChannels();

    S_SetSfxVolume(sfxVolume);
    // No music with Linux - another dummy.
    S_SetMusicVolume(musicVolume);

    // Allocating the internal channels for mixing
    // (the maximum numer of sounds rendered
    // simultaneously) within zone memory.
    channels = Z_NewArray<channel_t>(M_Settings().numChannels, PU_STATIC);

    // Free all channels for use
    for (i = 0; i < M_Settings().numChannels; i++)
        channels[i] = channel_t{};

    // no sounds are playing, and they are not mus_paused
    mus_paused = false;

    // Note that sounds have not been cached (yet).
    for (i = 1; i < numsfx; i++)
        S_sfx[i].lumpnum = S_sfx[i].usefulness = -1;
}


// ID24's music changers: the track a line put on in place of the level's
// ("" for none), and whether it loops.
static char g_musicChange[9] = {};
static bool g_musicChangeLoops = true;

//
// Per level startup code.
// Kills playing sounds at start of level,
//  determines music if any, changes music.
//
void S_Start()
{
    int cnum;

    // kill all playing sounds at start of level
    //  (trust me - a good idea)
    for (cnum = 0; cnum < M_Settings().numChannels; cnum++)
        if (channels[cnum].sfxinfo)
            S_StopChannel(cnum);

    // start new music for the level
    mus_paused = false;
    g_musicChange[0] = '\0';
    S_StartLevelMusic();

    nextcleanup = 15;
}

void S_StartLevelMusic()
{
    int mnum;
    if (D_Game().gamemode == commercial)
        mnum = mus_runnin + G_Session().gamemap - 1;
    else {
        int spmus[] = {
            // Song - Who? - Where?

            mus_e3m4, // American	e4m1
            mus_e3m2, // Romero	e4m2
            mus_e3m3, // Shawn	e4m3
            mus_e1m5, // American	e4m4
            mus_e2m7, // Tim 	e4m5
            mus_e2m4, // Romero	e4m6
            mus_e2m6, // J.Anderson	e4m7 CHIRON.WAD
            mus_e2m5, // Shawn	e4m8
            mus_e1m9  // Tim		e4m9
        };

        if (G_Session().gameepisode < 4)
            mnum = mus_e1m1 + (G_Session().gameepisode - 1) * 9 + G_Session().gamemap - 1;
        else
            mnum = spmus[G_Session().gamemap - 1];
    }

    // HACK FOR COMMERCIAL
    //  if (commercial && mnum > mus_e3m9)
    //      mnum -= mus_e3m9;

    // UMAPINFO's music for the map; maps past the original numbering
    // (MAP33 on, E5 on) borrow the original songs in turn.
    const MapInfo* info = G_MapInfo(G_Session().gameepisode, G_Session().gamemap);
    if (info && !info->music.empty() && S_ChangeMusicLump(info->music.c_str(), true))
        return;
    if (D_Game().gamemode == commercial && (mnum < mus_runnin || mnum > mus_ultima))
        mnum = mus_runnin + (G_Session().gamemap - 1) % (mus_ultima - mus_runnin + 1);
    S_ChangeMusic(mnum, true);
}

bool S_ChangeLevelMusic(const char* lump, bool looping)
{
    if (!S_ChangeMusicLump(lump, looping))
        return false;
    std::snprintf(g_musicChange, sizeof(g_musicChange), "%s", lump);
    g_musicChangeLoops = looping;
    return true;
}

void S_ResetLevelMusic()
{
    g_musicChange[0] = '\0';
    S_StartLevelMusic();
}

const char* S_LevelMusicChange(bool& looping)
{
    looping = g_musicChangeLoops;
    return g_musicChange;
}


static void S_StartSoundAtVolume(SoundSource origin, int sfx_id, int volume)
{
    int rc;
    int sep;
    int pitch;
    int priority;
    sfxinfo_t* sfx;
    int cnum;


    // Debug.
    /*I_Printf ("S_StartSoundAtVolume: playing sound %d (%s)\n",
  	   sfx_id, S_sfx[sfx_id].name );*/

    // check for bogus sound #
    if (sfx_id < 1 || sfx_id >= numsfx)
        I_Error("Bad sfx #: %d", sfx_id);

    sfx = &S_sfx[sfx_id];

    // Initialize sound parameters
    if (sfx->link) {
        pitch = sfx->pitch;
        priority = sfx->priority;
        volume += sfx->volume;

        if (volume < 1)
            return;

        if (volume > M_Settings().snd_SfxVolume)
            volume = M_Settings().snd_SfxVolume;
    } else {
        pitch = NORM_PITCH;
        priority = NORM_PRIORITY;
    }


    // Check to see if it is audible,
    //  and if not, modify the params
    if (origin && origin != players[G_Session().consoleplayer].mo) {
        rc = S_AdjustSoundParams(players[G_Session().consoleplayer].mo, origin, &volume, &sep,
                                 &pitch);

        if (origin.x() == players[G_Session().consoleplayer].mo->x &&
            origin.y() == players[G_Session().consoleplayer].mo->y) {
            sep = NORM_SEP;
        }

        if (!rc)
            return;
    } else {
        sep = NORM_SEP;
    }

    // hacks to vary the sfx pitches
    if (sfx_id >= sfx_sawup && sfx_id <= sfx_sawhit) {
        pitch += 8 - (M_Random() & 15);

        if (pitch < 0)
            pitch = 0;
        else if (pitch > 255)
            pitch = 255;
    } else if (sfx_id != sfx_itemup && sfx_id != sfx_tink) {
        pitch += 16 - (M_Random() & 31);

        if (pitch < 0)
            pitch = 0;
        else if (pitch > 255)
            pitch = 255;
    }

    // kill old sound
    S_StopSound(origin);

    // try to find a channel
    cnum = S_getChannel(origin, sfx);

    if (cnum < 0)
        return;

    //
    // This is supposed to handle the loading/caching.
    // For some odd reason, the caching is done nearly
    //  each time the sound is needed?
    //

    // get lumpnum if necessary
    if (sfx->lumpnum < 0)
        sfx->lumpnum = I_GetSfxLumpNum(sfx);

    // Sample data is loaded on demand by the sound backend (i_sound.cpp).

    // increase the usefulness
    if (sfx->usefulness++ < 0)
        sfx->usefulness = 1;

    // Assigns the handle to one of the channels in the
    //  mix/output buffer.
    channels[cnum].handle = I_StartSound(sfx_id,
                                         /*sfx->data,*/
                                         volume, sep, pitch, priority);
}

void S_StartSound(SoundSource origin, int sfx_id)
{
    S_StartSoundAtVolume(origin, sfx_id, M_Settings().snd_SfxVolume);


    // UNUSED. We had problems, had we not?
}


void S_StopSound(SoundSource origin)
{
    int cnum;

    for (cnum = 0; cnum < M_Settings().numChannels; cnum++) {
        if (channels[cnum].sfxinfo && channels[cnum].origin == origin) {
            S_StopChannel(cnum);
            break;
        }
    }
}


//
// Stop and resume music, during game PAUSE.
//
void S_PauseSound()
{
    if (mus_playing && !mus_paused) {
        I_PauseSong(mus_playing->handle);
        mus_paused = true;
    }
}

void S_ResumeSound()
{
    if (mus_playing && mus_paused) {
        I_ResumeSong(mus_playing->handle);
        mus_paused = false;
    }
}


//
// Updates music & sounds
//
void S_UpdateSounds(const mobj_t* listener)
{
    int audible;
    int cnum;
    int volume;
    int sep;
    int pitch;
    sfxinfo_t* sfx;
    channel_t* c;


    // Clean up unused data.
    // This is currently not done for 16bit (sounds cached static).
    // DOS 8bit remains.
    /*if (gametic > nextcleanup)
    {
	for (i=1 ; i<NUMSFX ; i++)
	{
	    if (S_sfx[i].usefulness < 1
		&& S_sfx[i].usefulness > -1)
	    {
		if (--S_sfx[i].usefulness == -1)
		{
		    Z_ChangeTag(S_sfx[i].data, PU_CACHE);
		    S_sfx[i].data = 0;
		}
	    }
	}
	nextcleanup = gametic + 15;
    }*/

    for (cnum = 0; cnum < M_Settings().numChannels; cnum++) {
        c = &channels[cnum];
        sfx = c->sfxinfo;

        if (c->sfxinfo) {
            if (I_SoundIsPlaying(c->handle)) {
                // initialize parameters
                volume = M_Settings().snd_SfxVolume;
                pitch = NORM_PITCH;
                sep = NORM_SEP;

                if (sfx->link) {
                    pitch = sfx->pitch;
                    volume += sfx->volume;
                    if (volume < 1) {
                        S_StopChannel(cnum);
                        continue;
                    } else if (volume > M_Settings().snd_SfxVolume) {
                        volume = M_Settings().snd_SfxVolume;
                    }
                }

                // check non-local sounds for distance clipping
                //  or modify their params
                if (c->origin && c->origin != listener) {
                    audible = S_AdjustSoundParams(listener, c->origin, &volume, &sep, &pitch);

                    if (!audible) {
                        S_StopChannel(cnum);
                    } else
                        I_UpdateSoundParams(c->handle, volume, sep, pitch);
                }
            } else {
                // if channel is allocated but sound has stopped,
                //  free it
                S_StopChannel(cnum);
            }
        }
    }
    // kill music if it is a single-play && finished
    // if (	mus_playing
    //      && !I_QrySongPlaying(mus_playing->handle)
    //      && !mus_paused )
    // S_StopMusic();
}


void S_SetMusicVolume(int volume)
{
    if (volume < 0 || volume > 127) {
        I_Error("Attempt to set music volume at %d", volume);
    }

    I_SetMusicVolume(127);
    I_SetMusicVolume(volume);
    M_EditSettings().snd_MusicVolume = volume;
}


void S_SetSfxVolume(int volume)
{
    if (volume < 0 || volume > 127)
        I_Error("Attempt to set sfx volume at %d", volume);

    M_EditSettings().snd_SfxVolume = volume;
}

//
// Starts some music with the music id found in sounds.h.
//
void S_StartMusic(int m_id)
{
    S_ChangeMusic(m_id, false);
}

void S_ChangeMusic(int musicnum, int looping)
{
    musicinfo_t* music;
    char namebuf[9];

    if ((musicnum <= mus_None) || (musicnum >= NUMMUSIC)) {
        I_Error("Bad music number %d", musicnum);
    } else
        music = &S_music[musicnum];

    if (mus_playing == music)
        return;

    // shutdown old music
    S_StopMusic();

    // get lumpnum if neccessary
    if (!music->lumpnum) {
        snprintf(namebuf, sizeof(namebuf), "d_%s", music->name);
        music->lumpnum = W_GetNumForName(namebuf);
    }

    // load & it
    I_Printf("music: D_%s\n", music->name ? music->name : "?");
    music->data = W_CacheLumpNumAs<void>(music->lumpnum, PU_MUSIC);
    music->handle = I_RegisterSong(music->data, W_LumpLength(music->lumpnum));

    // play it
    I_PlaySong(music->handle, looping);

    mus_playing = music;
}


bool S_ChangeMusicLump(const char* lump, int looping)
{
    static musicinfo_t custom;
    static char name[9];
    PER_GAME(custom, name);
    const int lumpnum = W_CheckNumForName(lump);
    if (lumpnum < 0)
        return false;
    if (mus_playing == &custom && custom.lumpnum == lumpnum)
        return true;
    S_StopMusic();
    std::snprintf(name, sizeof(name), "%s", lump);
    custom.name = name;
    custom.lumpnum = lumpnum;
    custom.data = W_CacheLumpNumAs<void>(lumpnum, PU_MUSIC);
    custom.handle = I_RegisterSong(custom.data, W_LumpLength(lumpnum));
    I_PlaySong(custom.handle, looping);
    mus_playing = &custom;
    return true;
}

static void S_StopMusic()
{
    if (mus_playing) {
        if (mus_paused)
            I_ResumeSong(mus_playing->handle);

        I_StopSong(mus_playing->handle);
        I_UnRegisterSong(mus_playing->handle);
        Z_ChangeTag(mus_playing->data, PU_CACHE);

        mus_playing->data = nullptr;
        mus_playing = nullptr;
    }
}


static void S_StopChannel(int cnum)
{
    int i;
    channel_t* c = &channels[cnum];

    if (c->sfxinfo) {
        // stop the sound playing
        if (I_SoundIsPlaying(c->handle)) {
            I_StopSound(c->handle);
        }

        // check to see
        //  if other channels are playing the sound
        for (i = 0; i < M_Settings().numChannels; i++) {
            if (cnum != i && c->sfxinfo == channels[i].sfxinfo) {
                break;
            }
        }

        // degrade usefulness of sound data
        c->sfxinfo->usefulness--;

        c->sfxinfo = nullptr;
    }
}


//
// Changes volume, stereo-separation, and pitch variables
//  from the norm of a sound effect to be played.
// If the sound is not audible, returns a 0.
// Otherwise, modifies parameters and returns 1.
//
static int S_AdjustSoundParams(const mobj_t* listener, SoundSource source, int* vol, int* sep,
                               int* pitch)
{
    fixed_t approx_dist;
    fixed_t adx;
    fixed_t ady;
    angle_t angle;

    // calculate the distance to sound origin
    //  and clip it if necessary
    adx = abs(listener->x - source.x());
    ady = abs(listener->y - source.y());

    // From _GG1_ p.428. Appox. eucledian distance fast.
    approx_dist = adx + ady - ((adx < ady ? adx : ady) >> 1);

    if (G_Session().gamemap != 8 && approx_dist > S_CLIPPING_DIST) {
        return 0;
    }

    // angle of source to listener
    angle = R_PointToAngle2(listener->x, listener->y, source.x(), source.y());

    if (angle > listener->angle)
        angle = angle - listener->angle;
    else
        angle = angle + (0xffffffff - listener->angle);

    angle >>= ANGLETOFINESHIFT;

    // stereo separation
    *sep = 128 - (FixedMul(S_STEREO_SWING, finesine[angle]) >> FRACBITS);

    // volume calculation
    if (approx_dist < S_CLOSE_DIST) {
        *vol = M_Settings().snd_SfxVolume;
    } else if (G_Session().gamemap == 8) {
        if (approx_dist > S_CLIPPING_DIST)
            approx_dist = S_CLIPPING_DIST;

        *vol = 15 +
               ((M_Settings().snd_SfxVolume - 15) * ((S_CLIPPING_DIST - approx_dist) >> FRACBITS)) /
                   S_ATTENUATOR;
    } else {
        // distance effect
        *vol = (M_Settings().snd_SfxVolume * ((S_CLIPPING_DIST - approx_dist) >> FRACBITS)) /
               S_ATTENUATOR;
    }

    return (*vol > 0);
}


//
// S_getChannel :
//   If none available, return -1.  Otherwise channel #.
//
static int S_getChannel(SoundSource origin, sfxinfo_t* sfxinfo)
{
    // channel number to use
    int cnum;

    channel_t* c;

    // Find an open channel
    for (cnum = 0; cnum < M_Settings().numChannels; cnum++) {
        if (!channels[cnum].sfxinfo)
            break;
        else if (origin && channels[cnum].origin == origin) {
            S_StopChannel(cnum);
            break;
        }
    }

    // None available
    if (cnum == M_Settings().numChannels) {
        // Look for lower priority
        for (cnum = 0; cnum < M_Settings().numChannels; cnum++)
            if (channels[cnum].sfxinfo->priority >= sfxinfo->priority)
                break;

        if (cnum == M_Settings().numChannels) {
            // FUCK!  No lower priority.  Sorry, Charlie.
            return -1;
        } else {
            // Otherwise, kick out lower priority.
            S_StopChannel(cnum);
        }
    }

    c = &channels[cnum];

    // channel is decided to be cnum.
    c->sfxinfo = sfxinfo;
    c->origin = origin;

    return cnum;
}

fixed_t SoundSource::x() const
{
    return mobj_ ? mobj_->x : point_->x;
}

fixed_t SoundSource::y() const
{
    return mobj_ ? mobj_->y : point_->y;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(nextcleanup, mus_paused, mus_playing, g_musicChange, g_musicChangeLoops, channels);

} // namespace engine
