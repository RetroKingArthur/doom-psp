// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: SETTINGS: the launcher's music, sounds and font.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::musicWads() -> const std::vector<MusicWad>&
{
    scanWads();
    return wads_.musicWads();
}

auto Launcher::fontWads() -> const std::vector<std::string>&
{
    scanWads();
    return wads_.fontWads();
}

auto Launcher::fontMissing() -> bool
{
    const std::string chosen = M_Settings().launcher_font_wad;
    if (chosen.empty() || chosen == kEachGamesFont)
        return false;
    const std::string path = fullPath(chosen);
    const Look& look = lookOf(path);
    return std::none_of(std::begin(look.font), std::end(look.font),
                        [](const std::vector<std::uint8_t>& g) { return g.size() >= 8; });
}

auto Launcher::autoFont() const -> std::string
{
    for (const Row& row : allRows_)
        for (const CatalogEntry* e : row.versions)
            if (!e->freedoom && !e->iwad.empty() && lookOf(e->iwad).ok)
                return e->iwad;
    return fallback_;
}

auto Launcher::applyFont() -> void
{
    const std::string chosen = M_Settings().launcher_font_wad;
    const std::string automatic = autoFont();
    g_fontLook = automatic.empty() ? nullptr : &lookOf(automatic);
    if (chosen == kEachGamesFont) {
        g_fontLook = nullptr;
    } else if (!chosen.empty() && !fontMissing()) {
        const std::string path = fullPath(chosen);
        g_fontLook = &lookOf(path);
    }
}

auto Launcher::fontWadShown() -> std::string
{
    const std::string chosen = M_Settings().launcher_font_wad;
    if (chosen == kEachGamesFont)
        return {};
    return chosen.empty() || fontMissing() ? autoFont() : fullPath(chosen);
}

auto Launcher::fontName() -> std::string
{
    const std::string chosen = M_Settings().launcher_font_wad;
    if (chosen == kEachGamesFont)
        return "EACH GAME'S OWN";
    if (chosen.empty()) {
        const std::string automatic = autoFont();
        return automatic.empty() ? "AUTO" : "AUTO (" + upperName(automatic) + ")";
    }
    return upperName(chosen) + (fontMissing() ? " (MISSING)" : "");
}

auto Launcher::changeFont(int turn) -> void
{
    std::vector<std::string> choices{"", kEachGamesFont};
    const auto& wads = fontWads();
    choices.insert(choices.end(), wads.begin(), wads.end());
    const auto found =
        std::find(choices.begin(), choices.end(), std::string(M_Settings().launcher_font_wad));
    const int count = static_cast<int>(choices.size());
    int at = found == choices.end() ? 0 : static_cast<int>(found - choices.begin());
    // One not listed for having the same letters as one that is: there.
    const std::uint32_t font = scannedOf(M_Settings().launcher_font_wad).font;
    for (std::size_t i = 0; found == choices.end() && font && i < wads.size(); ++i)
        if (scannedOf(wads[i]).font == font)
            at = static_cast<int>(i) + 2;
    setText(M_EditSettings().launcher_font_wad,
            choices[static_cast<std::size_t>(((at + turn) % count + count) % count)]);
    applyFont();
}

auto Launcher::musicIndex() -> int
{
    const std::string chosen = M_Settings().launcher_music_wad;
    const auto& wads = musicWads();
    for (int i = 0; i < static_cast<int>(wads.size()); ++i)
        if (wads[static_cast<std::size_t>(i)].path == chosen)
            return i;
    // One not listed for having the same songs as one that is: that one.
    const std::uint32_t music = scannedOf(chosen).music;
    for (int i = 0; i < static_cast<int>(wads.size()) && music; ++i)
        if (scannedOf(wads[static_cast<std::size_t>(i)].path).music == music)
            return i;
    return -1;
}

auto Launcher::scannedOf(const std::string& path) -> ScannedWad
{
    scanWads();
    return wads_.of(path);
}

auto Launcher::musicName() -> std::string
{
    const std::string chosen = M_Settings().launcher_music_wad;
    if (chosen.empty())
        return "NONE";
    return upperName(chosen) + (musicIndex() < 0 ? " (MISSING)" : "");
}

auto Launcher::songName() -> std::string
{
    const std::string song = M_Settings().launcher_music_song;
    if (musicIndex() < 0 || song.size() < 3)
        return "-";        // (none chosen, or its WAD is gone)
    return song.substr(2); // D_RUNNIN: RUNNIN
}

auto Launcher::anyGenmidi() -> const std::vector<std::uint8_t>&
{
    if (!genmidiFound_) {
        genmidiFound_ = true;
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (genmidi_.empty() && !e->iwad.empty())
                    genmidi_ = WadReader(e->iwad).read("GENMIDI");
    }
    return genmidi_;
}

auto Launcher::playMusic() -> void
{
    const std::string chosen = M_Settings().launcher_music_wad;
    const std::string song = M_Settings().launcher_music_song;
    if (!M_Settings().launcher_music || chosen.empty() || song.empty() || musicIndex() < 0) {
        if (M_Settings().launcher_music && !chosen.empty())
            I_Printf("launcher: music: %s is not there: none\n", chosen.c_str());
        I_PlayLauncherSong(nullptr, 0, nullptr, 0);
        return;
    }
    WadReader wad(fullPath(chosen));
    const std::vector<std::uint8_t> data = wad.read(song.c_str());
    std::vector<std::uint8_t> bank = wad.read("GENMIDI");
    if (bank.empty())
        bank = anyGenmidi();
    I_Printf("launcher: music: %s from %s%s\n", song.c_str(), chosen.c_str(),
             data.empty() ? " (not found: none)" : "");
    I_PlayLauncherSong(bank.empty() ? nullptr : bank.data(), bank.size(),
                       data.empty() ? nullptr : data.data(), data.size());
}

auto Launcher::changeMusic(int turn) -> void
{
    const auto& wads = musicWads();
    const int count = static_cast<int>(wads.size()) + 1; // and NONE
    const int at = musicIndex() + 1;                     // NONE (or missing): 0
    const int next = ((at + turn) % count + count) % count;
    if (next == 0) {
        setText(M_EditSettings().launcher_music_wad, "");
        setText(M_EditSettings().launcher_music_song, "");
    } else {
        const MusicWad& wad = wads[static_cast<std::size_t>(next - 1)];
        std::string song = wad.songs.front();
        // Its title song, else its first level's.
        for (const char* title : {"D_INTRO", "D_DM2TTL", "D_INTROA", "D_E1M1", "D_RUNNIN"})
            if (std::find(wad.songs.begin(), wad.songs.end(), title) != wad.songs.end()) {
                song = title;
                break;
            }
        setText(M_EditSettings().launcher_music_wad, wad.path);
        setText(M_EditSettings().launcher_music_song, song);
    }
    playMusic();
}

auto Launcher::changeSong(int turn) -> void
{
    const int at = musicIndex();
    if (at < 0)
        return;
    const auto& songs = musicWads()[static_cast<std::size_t>(at)].songs;
    const auto found =
        std::find(songs.begin(), songs.end(), std::string(M_Settings().launcher_music_song));
    const int count = static_cast<int>(songs.size());
    const int index = found == songs.end() ? 0 : static_cast<int>(found - songs.begin());
    setText(M_EditSettings().launcher_music_song,
            songs[static_cast<std::size_t>(((index + turn) % count + count) % count)]);
    playMusic();
}

auto Launcher::drawSettings(const Look& look) -> void
{
    // Darker behind the text than the list's background.
    const std::uint8_t* dark = &look.colormap[20 * 256];
    for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i)
        screens[0][i] = dark[screens[0][i]];
    const std::string ok = button(V_ConfirmButton());
    const std::string backKey = button(V_BackButton());
    const std::string change = button(PadGlyph::LeftRight);
    if (screen_ == Screen::Multiplayer) {
        drawMultiplayer(look, ok, backKey);
        return;
    }
    if (screen_ == Screen::Found) {
        drawFound(look, ok, backKey);
        return;
    }
    if (screen_ == Screen::GameDetails) {
        drawGameDetails(look, backKey);
        return;
    }
    if (screen_ == Screen::Gallery) {
        drawGallery(look);
        return;
    }
    if (screen_ == Screen::Cache) {
        drawCache(look);
        return;
    }
    if (screen_ == Screen::Options) {
        const std::string heading = "OPTIONS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        static const char* const kOptions[kOptionCount] = {
            "KEY BINDINGS", "SETTINGS", "MULTIPLAYER", "CUSTOMIZATION",
            "GET MODS",     "CACHE",    "GALLERY",     "HELP"};
        for (int i = 0; i < kOptionCount; ++i) {
            const int y = kListTop + i * kRowHeight;
            if (i == option_)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, kOptions[i], i == option_ ? look.white : nullptr);
        }
        // (What it is: not all said by its name.)
        const std::string note = option_ == 4   ? "FROM THE INTERNET, YOUR COMPUTER OR PHONE"
                                 : option_ == 6 ? "YOUR SCREENSHOTS (THE SOUND BUTTON)"
                                                : "";
        drawFooter(look,
                   {note, Tone::Grey, {{V_ConfirmButton(), "OPEN"}, {V_BackButton(), "BACK"}}});
        return;
    }
    if (screen_ == Screen::GetMods) {
        drawGetMods(look);
        return;
    }
    if (screen_ == Screen::Settings) {
        const std::string heading = "SETTINGS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        drawTabBar(look, {"GRAPHICS", "SOUND", "LAUNCHER", "DEBUG"}, settingsTab_);
        static const char* const kScreens[] = {"FULL", "4:3", "WIDE"};
        static const char* const kSynths[] = {"OPL2", "OPL3", "SOUNDFONT", "DMXOPL3"};
        const std::string font = M_Settings().snd_soundfont;
        const std::string rows[kSettingRows][2] = {
            {"SCREEN", kScreens[std::clamp(M_Settings().video_keep_aspect, 0, 2)]},
            {"SMOOTHING", M_Settings().video_smooth ? "ON" : "OFF"},
            {"CROSSHAIR", M_CrosshairName(M_Settings().video_crosshair)},
            {"FRAME RATE", M_Settings().video_interpolate ? "60 FPS" : "35 FPS"},
            {"MUSIC PLAYED ON", kSynths[std::clamp(M_Settings().snd_synth, 0, 3)]},
            {"SOUNDFONT", font.empty() ? "NONE" : soundFontName(font)},
            {"OPL EMULATOR", M_Settings().snd_oplfast ? "FAST" : "EXACT"},
            {"MUSIC VOLUME", std::to_string(M_Settings().snd_MusicVolume)},
            {"EFFECTS VOLUME", std::to_string(M_Settings().snd_SfxVolume)},
            {"MUSIC", M_Settings().launcher_music ? "ON" : "OFF"},
            {"MUSIC FROM", musicName()},
            {"SONG", songName()},
            {"SOUNDS", M_Settings().launcher_sounds ? "ON" : "OFF"},
            {"FONT", fontName()},
            {"DEBUG OPTIONS", M_Settings().debug_options ? "ON" : "OFF"},
            {"LOGGING", M_Settings().debug_logging ? "ON" : "OFF"},
        };
        const std::vector<int>& tabRows = settingsRows(settingsTab_);
        for (int r = 0; r < static_cast<int>(tabRows.size()); ++r) {
            const int i = tabRows[static_cast<std::size_t>(r)];
            const int y = kListTop + r * kRowHeight;
            const bool selected = r == setting_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, rows[i][0], selected ? look.white : nullptr);
            const int right = SCREENWIDTH - 12;
            const std::string value =
                fit(look, "< " + rows[i][1] + " >", right - 28 - textWidth(look, rows[i][0]) - 12);
            drawText(look, right - textWidth(look, value), y, value,
                     selected ? look.white : look.grey);
        }
        static const char* const kNotes[kSettingRows] = {
            "WIDE FILLS THE SCREEN, 4:3 AS MADE, FULL STRETCHED",
            "SOFTER PIXELS AS THE PICTURE IS SCALED UP",
            "A MARK WHERE YOU AIM: OFF, OR ITS COLOUR",
            "60 DRAWS WHAT MOVES BETWEEN DOOM'S 35 TICS",
            "OPL AS ON DOS, DMXOPL3, OR A SOUNDFONT",
            "A .SF2 FILE IN WADS/SOUNDFONTS",
            "EXACT TO THE CHIP, OR FAST: 5 TIMES QUICKER",
            "THE MUSIC'S VOLUME, IN THE GAMES TOO",
            "THE SOUNDS' VOLUME, IN THE GAMES TOO",
            "MUSIC IN THE LAUNCHER: ON OR OFF",
            "A WAD YOU HAVE WITH SONGS (EACH SET ONCE)",
            "THAT WAD'S SONGS: CHANGING ONE PLAYS IT",
            "DOOM'S MENU SOUNDS AS YOU MOVE AND CHOOSE",
            "THE LAUNCHER'S LETTERS (EACH FONT ONCE)",
            "FPS COUNTER AND HW TEST IN GAME MENUS",
            "WRITES DOOM.LOG, TO FIND PROBLEMS",
        };
        const int chosen = tabRows[static_cast<std::size_t>(
            std::clamp(setting_, 0, static_cast<int>(tabRows.size()) - 1))];
        const bool noFonts = chosen == kSettingSoundFont && I_SoundFonts().empty();
        drawFooter(look, {noFonts ? "PUT .SF2 FILES IN WADS/SOUNDFONTS" : kNotes[chosen],
                          Tone::Grey,
                          {{PadGlyph::LeftRight, "CHANGE"}, {V_BackButton(), "BACK"}}});
        return;
    }
    if (screen_ == Screen::Player) {
        drawPlayer(look, ok, backKey, change);
        return;
    }
    if (screen_ == Screen::Servers) {
        drawServers(look, ok, backKey);
        return;
    }
    if (screen_ == Screen::Wifi) {
        drawWifi(look, ok, backKey);
        return;
    }
    if (screen_ == Screen::Customize) {
        drawCustomize(look);
        return;
    }
    if (screen_ == Screen::BotEdit) {
        drawBotEdit(look);
        return;
    }
    if (screen_ == Screen::QuickChat) {
        drawQuickChat(look, ok, backKey);
        return;
    }
    if (screen_ == Screen::Help) {
        drawHelp(look);
        return;
    }
    const std::string heading = "KEY BINDINGS";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    constexpr int kTop = 20;
    constexpr int kStep = 11; // (PRESET, STICK and 12 buttons: the last at 163)
    // PRESET: the one the buttons are, else CUSTOM.
    const int preset = presetOf();
    {
        const bool selected = binding_ == 0;
        if (selected)
            drawText(look, 18, kTop, ">", look.white);
        drawText(look, 28, kTop, "PRESET", selected ? look.white : nullptr);
        const std::string shown =
            std::string("< ") +
            (preset < 0 ? "CUSTOM" : presets()[static_cast<std::size_t>(preset)].name) + " >";
        drawText(look, SCREENWIDTH - 12 - textWidth(look, shown), kTop, shown,
                 selected ? look.white : look.gold);
    }
    {
        // STICK: what its left and right do.
        const int y = kTop + kBindingStick * kStep;
        const bool selected = binding_ == kBindingStick;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, "STICK", selected ? look.white : nullptr);
        const std::string shown =
            std::string("< ") + M_StickName(M_Settings().joy_stick_mode) + " >";
        drawText(look, SCREENWIDTH - 12 - textWidth(look, shown), y, shown,
                 selected ? look.white : look.grey);
    }
    for (int b = 0; b < platform::kPadButtonCount; ++b) {
        const int y = kTop + (b + kBindingFirstButton) * kStep;
        const bool selected = b + kBindingFirstButton == binding_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        const bool fixed = b == kFixedButton;
        // The button, then its name the same gap after it (START and
        // SELECT are wider than the others).
        const std::string glyph = button(V_PadButtonGlyph(b));
        drawText(look, 28, y, glyph, nullptr);
        drawText(look, 28 + textWidth(look, glyph) + 4, y, kButtonNames[b],
                 fixed      ? look.grey
                 : selected ? look.white
                            : nullptr);
        const std::string action = actionName(M_Settings().pad_bindings[b]);
        const std::string shown = fixed ? action : "< " + action + " >";
        drawText(look, SCREENWIDTH - 12 - textWidth(look, shown), y, shown,
                 fixed      ? look.grey
                 : selected ? look.white
                            : look.grey);
    }
    const bool fixedRow = binding_ - kBindingFirstButton == kFixedButton;
    const std::string note = binding_ == kBindingStick
                                 ? "WHAT ITS LEFT AND RIGHT DO: TURN OR STRAFE"
                             : preset < 0 ? "YOUR OWN: A PRESET REPLACES THEM ALL"
                                          : presets()[static_cast<std::size_t>(preset)].about;
    drawFooter(look, {note,
                      Tone::Grey,
                      {{PadGlyph::LeftRight, fixedRow ? "" : "CHANGE"}, {V_BackButton(), "BACK"}}});
}

// SETTINGS' tabs: the rows of each.
auto Launcher::settingsRows(int tab) -> const std::vector<int>&
{
    static const std::vector<int> kTabs[] = {
        {kSettingScreen, kSettingSmooth, kSettingCrosshair, kSettingFrameRate},
        {kSettingSynth, kSettingSoundFont, kSettingOplFast, kSettingMusicVolume,
         kSettingEffectsVolume},
        {kSettingMusicOn, kSettingMusic, kSettingSong, kSettingSounds, kSettingFont},
        {kSettingDebug, kSettingLogging},
    };
    return kTabs[std::clamp(tab, 0, 3)];
}

// A SoundFont's file name as shown: without ".sf2", in capitals.
auto Launcher::soundFontName(const std::string& file) -> std::string
{
    std::string name = file;
    const std::size_t dot = name.rfind('.');
    if (dot != std::string::npos)
        name.erase(dot);
    for (char& c : name)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return name;
}

// SOUND's MUSIC PLAYED ON and SOUNDFONT: what plays the music, at once (the
// launcher's song goes on, on it).
auto Launcher::changeSynth(int turn) -> void
{
    // In the order shown: OPL2, OPL3, DMXOPL3, SOUNDFONT (snd_synth 0, 1, 3, 2).
    static const int kOrder[] = {0, 1, 3, 2};
    const std::vector<std::string> fonts = I_SoundFonts();
    int at = 0;
    while (at < 3 && kOrder[at] != M_Settings().snd_synth)
        ++at;
    at = (at + (turn > 0 ? 1 : 3)) % 4;
    if (kOrder[at] == 2 && fonts.empty()) // (no SoundFont to play on)
        at = (at + (turn > 0 ? 1 : 3)) % 4;
    const int synth = kOrder[at];
    M_EditSettings().snd_synth = synth;
    if (synth == 2 && std::find(fonts.begin(), fonts.end(),
                                std::string(M_Settings().snd_soundfont)) == fonts.end())
        setText(M_EditSettings().snd_soundfont, fonts.front());
    I_ApplyMusicSynth();
    playMusic(); // (its song again, with the instruments chosen: DMXOPL3's or the game's)
}

auto Launcher::changeSoundFont(int turn) -> void
{
    const std::vector<std::string> fonts = I_SoundFonts();
    if (fonts.empty())
        return;
    const auto at = std::find(fonts.begin(), fonts.end(), std::string(M_Settings().snd_soundfont));
    const int count = static_cast<int>(fonts.size());
    int i = at == fonts.end() ? 0 : static_cast<int>(at - fonts.begin());
    if (at != fonts.end())
        i = (i + (turn > 0 ? 1 : count - 1)) % count;
    setText(M_EditSettings().snd_soundfont, fonts[static_cast<std::size_t>(i)]);
    M_EditSettings().snd_synth = 2; // (choosing one is to hear it)
    I_ApplyMusicSynth();
}

// Screen::Settings's buttons.
auto Launcher::handleSettings(const Input& in) -> const CatalogEntry*
{
    // L and R: the tabs. In a tab: up and down choose, left and right
    // (and Cross) change.
    const int tabTurn = in.down(platform::PadButton::RShoulder)   ? 1
                        : in.down(platform::PadButton::LShoulder) ? 3
                                                                  : 0;
    if (tabTurn) {
        settingsTab_ = (settingsTab_ + tabTurn) % 4;
        setting_ = 0;
        sound("DSPSTOP");
    }
    const std::vector<int>& tabRows = settingsRows(settingsTab_);
    setting_ = std::clamp(setting_ + in.upDown, 0, static_cast<int>(tabRows.size()) - 1);
    const int row = tabRows[static_cast<std::size_t>(setting_)];
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                     : in.down(in.confirm)                ? 1
                                                          : 0;
    if (turn) {
        if (row == kSettingScreen) {
            // 4:3, WIDE, FULL in turn (the setting's 1, 2, 0).
            static const int kOrder[] = {1, 2, 0};
            int at = 0;
            while (at < 2 && kOrder[at] != M_Settings().video_keep_aspect)
                ++at;
            M_EditSettings().video_keep_aspect = kOrder[(at + (turn > 0 ? 1 : 2)) % 3];
        } else if (row == kSettingSmooth)
            M_EditSettings().video_smooth = !M_Settings().video_smooth;
        else if (row == kSettingCrosshair)
            M_EditSettings().video_crosshair =
                (M_Settings().video_crosshair + (turn > 0 ? 1 : kCrosshairChoices - 1)) %
                kCrosshairChoices;
        else if (row == kSettingFrameRate)
            M_EditSettings().video_interpolate = !M_Settings().video_interpolate;
        else if (row == kSettingSynth)
            changeSynth(turn);
        else if (row == kSettingSoundFont)
            changeSoundFont(turn);
        else if (row == kSettingOplFast) {
            M_EditSettings().snd_oplfast = !M_Settings().snd_oplfast;
            I_ApplyMusicSynth();
        } else if (row == kSettingMusicVolume) {
            M_EditSettings().snd_MusicVolume =
                std::clamp(M_Settings().snd_MusicVolume + turn, 0, 15);
            I_SetMusicVolume(M_Settings().snd_MusicVolume);
        } else if (row == kSettingEffectsVolume)
            M_EditSettings().snd_SfxVolume = std::clamp(M_Settings().snd_SfxVolume + turn, 0, 15);
        else if (row == kSettingMusicOn) {
            M_EditSettings().launcher_music = !M_Settings().launcher_music;
            playMusic();
        } else if (row == kSettingMusic)
            changeMusic(turn);
        else if (row == kSettingSong)
            changeSong(turn);
        else if (row == kSettingSounds)
            M_EditSettings().launcher_sounds = !M_Settings().launcher_sounds;
        else if (row == kSettingFont)
            changeFont(turn);
        else if (row == kSettingLogging) {
            M_EditSettings().debug_logging = !M_Settings().debug_logging;
            platform::system().setLogging(M_Settings().debug_logging != 0);
        } else
            M_EditSettings().debug_options = !M_Settings().debug_options;
        sound("DSSTNMOV");
    }
    if (in.back) {
        M_SaveDefaults();
        screen_ = Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
