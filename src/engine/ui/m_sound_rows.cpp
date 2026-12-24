// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/m_sound_rows.h"

#include "game/m_settings.h"
#include "sys/i_sound.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace engine {

namespace {

// What MUSIC can be: a SoundFont (a .sf2 file's name; "": the one built
// in), or the OPL (snd_opl).
struct MusicChoice
{
    int music; // (snd_music)
    std::string what;
    bool operator==(const MusicChoice& o) const { return music == o.music && what == o.what; }
};

// As chosen. (A SoundFont, and none built in: the OPL plays.)
MusicChoice musicChosen()
{
    if (const std::string font = M_SoundFontFile(); !font.empty())
        return {1, font};
    if (M_Settings().snd_music && !I_BuiltinSoundFont().empty())
        return {1, ""};
    return {0, M_Settings().snd_opl};
}

// A file's name as shown: without its extension, in capitals.
std::string shownName(std::string name)
{
    if (const std::size_t dot = name.rfind('.'); dot != std::string::npos)
        name.erase(dot);
    for (char& c : name)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return name;
}

// MUSIC in turn: the SoundFont built in, OPL2, DMXOPL3, then the files in
// WADS/SOUNDFONTS/: the .sf2 SoundFonts and the .op2 banks (for the OPL).
void changeMusic(int turn, const std::vector<std::string>& soundFonts)
{
    std::vector<MusicChoice> choices;
    if (!I_BuiltinSoundFont().empty())
        choices.push_back({1, ""});
    choices.push_back({0, "OPL2"});
    choices.push_back({0, "DMXOPL3"});
    for (const std::string& font : soundFonts)
        if (!I_IsBuiltinSoundFont(font))
            choices.push_back({1, font});
    for (const std::string& bank : I_OplBanks())
        choices.push_back({0, bank});
    const int count = static_cast<int>(choices.size());
    const auto found = std::find(choices.begin(), choices.end(), musicChosen());
    // (One not among them, from the file of settings: to the first.)
    const int at = found == choices.end()
                       ? 0
                       : (static_cast<int>(found - choices.begin()) + turn + count) % count;
    const MusicChoice& next = choices[static_cast<std::size_t>(at)];
    Settings& set = M_EditSettings();
    set.snd_music = next.music;
    // (Kept, as the config's strings are.)
    (next.music ? set.snd_soundfont : set.snd_opl) = strdup(next.what.c_str());
    I_ApplyMusicSynth();
}

std::string musicNote()
{
    const MusicChoice choice = musicChosen();
    if (choice.music)
        // (Or why it does not play.)
        return I_SoundFontProblem().empty() ? "RECORDED INSTRUMENTS (A SOUNDFONT)"
                                            : I_SoundFontProblem();
    if (choice.what == "OPL2")
        return "THE SOUND BLASTER'S CHIP, AS ON DOS";
    if (choice.what == "DMXOPL3")
        return "THE OPL3 WITH DMXOPL3'S INSTRUMENTS";
    return "A .OP2 BANK'S INSTRUMENTS, ON THE OPL3";
}

} // namespace

std::string M_SoundFontFile()
{
    const std::string font = M_Settings().snd_soundfont;
    return M_Settings().snd_music && !font.empty() && !I_IsBuiltinSoundFont(font) ? font : "";
}

std::vector<SoundRow> M_SoundRows()
{
    std::vector<SoundRow> rows{SoundRow::Music, SoundRow::Reverb};
    if (M_Settings().snd_reverb)
        rows.insert(rows.end(),
                    {SoundRow::ReverbAmount, SoundRow::ReverbRoom, SoundRow::ReverbBright});
    rows.insert(rows.end(), {SoundRow::MusicVolume, SoundRow::EffectsVolume});
    return rows;
}

SettingRow M_DescribeSoundRow(SoundRow row)
{
    static const char* const kReverbs[] = {"OFF", "MUSIC", "MUSIC + EFFECTS"};
    const Settings& set = M_Settings();
    switch (row) {
    case SoundRow::Music: {
        const MusicChoice choice = musicChosen();
        return {"MUSIC",
                choice.music && choice.what.empty() ? std::string(I_BuiltinSoundFont())
                                                    : shownName(choice.what),
                musicNote(), false};
    }
    case SoundRow::Reverb:
        return {"REVERB", kReverbs[std::clamp(set.snd_reverb, 0, 2)],
                "A ROOM'S ECHO: ON THE MUSIC, OR ON ALL", false};
    case SoundRow::ReverbAmount:
        return {"AMOUNT", std::to_string(set.snd_reverb_amount), "HOW LOUD THE ECHO IS", true};
    case SoundRow::ReverbRoom:
        return {"ROOM SIZE", std::to_string(set.snd_reverb_room), "A SMALL ROOM TO A LARGE HALL",
                true};
    case SoundRow::ReverbBright:
        return {"BRIGHTNESS", std::to_string(set.snd_reverb_bright),
                "A SOFT, DULL ECHO TO A BRIGHT ONE", true};
    case SoundRow::MusicVolume:
        return {"MUSIC VOLUME", std::to_string(set.snd_MusicVolume),
                "IN THE LAUNCHER AND THE GAMES", false};
    case SoundRow::EffectsVolume:
        return {"EFFECTS VOLUME", std::to_string(set.snd_SfxVolume),
                "IN THE LAUNCHER AND THE GAMES", false};
    }
    return {};
}

std::vector<SettingRow> M_DescribeSoundRows()
{
    std::vector<SettingRow> rows;
    for (const SoundRow row : M_SoundRows())
        rows.push_back(M_DescribeSoundRow(row));
    return rows;
}

void M_ChangeSoundRow(SoundRow row, int turn, const std::vector<std::string>& soundFonts)
{
    Settings& set = M_EditSettings();
    auto step = [turn](int& value, int least, int most) {
        value = std::clamp(value + turn, least, most);
    };
    switch (row) {
    case SoundRow::Music:
        changeMusic(turn, soundFonts);
        return;
    case SoundRow::Reverb:
        set.snd_reverb = (set.snd_reverb + turn + 3) % 3;
        break;
    case SoundRow::ReverbAmount:
        step(set.snd_reverb_amount, 1, 10);
        break;
    case SoundRow::ReverbRoom:
        step(set.snd_reverb_room, 1, 10);
        break;
    case SoundRow::ReverbBright:
        step(set.snd_reverb_bright, 1, 10);
        break;
    case SoundRow::MusicVolume:
        step(set.snd_MusicVolume, 0, 15);
        I_SetMusicVolume(set.snd_MusicVolume);
        return;
    case SoundRow::EffectsVolume:
        step(set.snd_SfxVolume, 0, 15); // (each sound's from now on)
        return;
    }
    I_ApplyMusicSynth();
}

} // namespace engine
