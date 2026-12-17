// SPDX-License-Identifier: GPL-2.0-or-later
//
// The sound settings as rows to choose and change: the launcher's SETTINGS
// (its SOUND tab) and the game's settings page show the same ones, each in
// its own way. A change is heard at once.
//
#pragma once

#include <string>
#include <vector>

namespace engine {

enum class SoundRow
{
    Music,  // what plays it: a SoundFont, an OPL chip, a .op2 bank on one
    Reverb, // then its rows, while on
    ReverbAmount,
    ReverbRoom,
    ReverbBright,
    MusicVolume,
    EffectsVolume,
};

// The rows there are now, from the top.
std::vector<SoundRow> M_SoundRows();

struct SettingRow
{
    std::string name, value;
    std::string note; // what it is, for the bottom line
    bool sub;         // (one of the row above's: set in)
};
SettingRow M_DescribeSoundRow(SoundRow row);

// The value after (turn 1) or before (-1). `soundFonts`: the .sf2 files
// MUSIC offers besides the SoundFont built in. (The song's OPL instruments
// may be others then: the launcher plays it anew, a game calls
// I_ApplyMusicBank.)
void M_ChangeSoundRow(SoundRow row, int turn, const std::vector<std::string>& soundFonts);

// The .sf2 file chosen for MUSIC; "" when it is the one built in, or the OPL.
std::string M_SoundFontFile();

} // namespace engine
