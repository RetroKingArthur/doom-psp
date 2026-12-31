// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: SETTINGS: the launcher's music, sounds and font.
//
#include "launcher/launcher_class.h"

#include "game/d_diag.h"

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
    for (int i = 0; i < SCREENPITCH * SCREENHEIGHT; ++i)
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
    if (screen_ == Screen::Update) {
        drawUpdate(look);
        return;
    }
    if (screen_ == Screen::Options) {
        const std::string heading = "OPTIONS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        const std::vector<OptionRow>& rows = optionRows();
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const int y = kListTop + i * kRowHeight;
            if (i == option_)
                drawText(look, 18, y, ">", look.white);
            drawText(look, 28, y, rows[static_cast<std::size_t>(i)].name,
                     i == option_ ? look.white : nullptr);
        }
        const std::string note = rows[static_cast<std::size_t>(option_)].note;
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
        drawTabBar(look, {"GRAPHICS", "SOUND", "CONTROLS", "LAYOUT", "LAUNCHER", "DEBUG"},
                   settingsTab_);
        const std::vector<SettingRow> rows = settingsRows();
        V_DrawSettingRows(rows, setting_, kListTop, fontOn(look));
        const SettingRow& chosen = rows[static_cast<std::size_t>(
            std::clamp(setting_, 0, static_cast<int>(rows.size()) - 1))];
        const V_Hint change = chosen.action.empty() ? V_Hint{PadGlyph::LeftRight, "CHANGE"}
                                                    : V_Hint{V_ConfirmButton(), chosen.action};
        drawFooter(look, {chosen.note, Tone::Grey, {change, {V_BackButton(), "BACK"}}});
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
    if (screen_ == Screen::MyGames) {
        drawMyGames(look);
        return;
    }
    if (screen_ == Screen::MyGameEdit || screen_ == Screen::MyGamePick) {
        drawMyGameEdit(look);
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
    constexpr int kTop = 24; // (so that all fit)
    const std::vector<SettingRow> rows = M_DescribeBindingRows();
    V_DrawSettingRows(rows, binding_, kTop, fontOn(look));
    const SettingRow& chosen = rows[static_cast<std::size_t>(binding_)];
    drawFooter(look,
               {chosen.note,
                Tone::Grey,
                {{PadGlyph::LeftRight, chosen.fixed ? "" : "CHANGE"}, {V_BackButton(), "BACK"}}});
}

// SETTINGS' tab shown: its rows. (The game's settings page has those up to
// LAYOUT too, and GAME, its own.)
auto Launcher::settingsRows() -> std::vector<SettingRow>
{
    const auto onOff = [](int value) { return value ? "ON" : "OFF"; };
    switch (settingsTab_) {
    case kGraphicsTab:
        return M_DescribeGraphicsRows();
    case kSoundTab:
        return M_DescribeSoundRows();
    case kControlsTab:
        return M_DescribeControlRows();
    case kLayoutTab:
        return M_DescribeLayoutRows();
    case kLauncherTab:
        // (Its own SCREEN and SMOOTHING: the game's are GRAPHICS'.)
        return {{"SCREEN", M_ScreenName(M_Settings().launcher_screen),
                 M_Settings().launcher_screen == kScreenNative
                     ? "THE LAUNCHER AT THE SCREEN'S OWN PIXELS: SHARP"
                     : "THE LAUNCHER'S; THE GAME'S IS IN GRAPHICS"},
                {"SMOOTHING", onOff(M_Settings().launcher_smooth),
                 "SOFTER PIXELS AS THE LAUNCHER IS SCALED UP"},
                {"MUSIC", onOff(M_Settings().launcher_music), "MUSIC IN THE LAUNCHER: ON OR OFF"},
                {"MUSIC FROM", musicName(), "A WAD YOU HAVE WITH SONGS (EACH SET ONCE)"},
                {"SONG", songName(), "THAT WAD'S SONGS: CHANGING ONE PLAYS IT"},
                {"SOUNDS", onOff(M_Settings().launcher_sounds),
                 "DOOM'S MENU SOUNDS, HERE IN THE LAUNCHER"},
                {"FONT", fontName(), "THE LAUNCHER'S LETTERS (EACH FONT ONCE)"},
                {"AUTO CHECK", onOff(M_Settings().launcher_update_check),
                 "A NEW VERSION LOOKED FOR ONCE A DAY (WI-FI AUTO)"}};
    default:
        return {
            {"DEBUG OPTIONS", onOff(M_Settings().debug_options),
             "MORE FIGURES WITH SHOW FPS, AND HW TEST"},
            {"LOGGING", onOff(M_Settings().debug_logging), "LOGS IN PSPDOOM/DEBUG, TO SEND US"}};
    }
}

auto Launcher::changeSetting(int index, int turn) -> void
{
    Settings& set = M_EditSettings();
    switch (settingsTab_) {
    case kGraphicsTab:
        M_ChangeGraphicsRow(index, turn); // (applied at once: M_SettingsChanged)
        return;
    case kSoundTab: {
        const SoundRow row = M_SoundRows()[static_cast<std::size_t>(index)];
        M_ChangeSoundRow(row, turn, I_SoundFonts());
        if (row == SoundRow::Music)
            playMusic(); // (its instruments may be others)
        return;
    }
    case kControlsTab:
        if (index == kKeyBindingsRow) {
            binding_ = 0;
            bindingsBack_ = Screen::Settings;
            screen_ = Screen::Bindings;
        } else
            M_ChangeControlRow(index, turn);
        return;
    case kLayoutTab:
        M_ChangeLayoutRow(index, turn);
        return;
    case kLauncherTab: // (settingsRows' order)
        if (index == 0) {
            set.launcher_screen = M_TurnScreen(set.launcher_screen, turn);
            M_SettingsChanged(SettingGroup::Video); // (its frame made again at once)
        } else if (index == 1) {
            set.launcher_smooth = !set.launcher_smooth;
            M_SettingsChanged(SettingGroup::Video);
        } else if (index == 2) {
            set.launcher_music = !set.launcher_music;
            playMusic();
        } else if (index == 3)
            changeMusic(turn);
        else if (index == 4)
            changeSong(turn);
        else if (index == 5)
            set.launcher_sounds = !set.launcher_sounds;
        else if (index == 6)
            changeFont(turn);
        else
            set.launcher_update_check = !set.launcher_update_check;
        return;
    default:
        if (index == 0) {
            set.debug_options = !set.debug_options;
        } else {
            set.debug_logging = !set.debug_logging;
            platform::system().setLogging(set.debug_logging != 0);
            D_DiagStart(); // (on: the machine and the settings, first)
        }
    }
}

// Screen::Settings's buttons.
auto Launcher::handleSettings(const Input& in) -> const CatalogEntry*
{
    // L and R: the tabs. In a tab: up and down choose, left and right
    // (and Cross) change.
    const int tabTurn = in.down(platform::PadButton::RShoulder)   ? 1
                        : in.down(platform::PadButton::LShoulder) ? -1
                                                                  : 0;
    if (tabTurn) {
        settingsTab_ = V_TurnTab(settingsTab_, tabTurn, kSettingsTabs);
        setting_ = 0;
        sound("DSPSTOP");
    }
    const std::vector<SettingRow> rows = settingsRows();
    setting_ = std::clamp(setting_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    // (Something to open: by the confirm button alone.)
    const bool opens = !rows[static_cast<std::size_t>(setting_)].action.empty();
    const int turn = in.down(in.confirm)                   ? 1
                     : opens                               ? 0
                     : in.down(platform::PadButton::Right) ? 1
                     : in.down(platform::PadButton::Left)  ? -1
                                                           : 0;
    if (turn) {
        changeSetting(setting_, turn);
        sound("DSSTNMOV");
    }
    if (in.back) {
        M_SaveDefaults();
        screen_ = Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
