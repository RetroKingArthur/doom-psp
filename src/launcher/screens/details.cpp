// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: GAME DETAILS: what a game is and where PLAY starts it (LEVEL,
// SKILL), the levels finished, its MAPS and MODS.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::openDetails() -> void
{
    screen_ = Screen::GameDetails;
    if (detailsOf_ != entry().key) {
        detailsOf_ = entry().key;
        detailsPage_ = 0;
        startLevel_ = 0;
        startSkill_ = 2;
        startHardcore_ = false;
        startRow_ = 0;
        showHardcore_ = false;
        demoRow_ = 0;
    }
    demoDeleteArmed_ = -1;
    demos_ = DD_List(cacheName(entry()));
    finished_ = DR_Read(cacheName(entry()));
    hardcoreFinished_ = DR_Read(cacheName(entry()), RecordKind::Hardcore);
    cacheBytes_ = DC_GameBytes(cacheName(entry()));
    cacheLevels_ = R_KeptLevels(cacheName(entry()));
}

auto Launcher::scanSaves(const CatalogEntry& e) -> void
{
    if (savesScanned_ && savesOf_ == e.saveId)
        return;
    platform::saveStorage().setGame(e.saveId, e.title);
    for (int slot = 0; slot < SAVESLOTS; ++slot) {
        SavedSlot& saved = saves_[static_cast<std::size_t>(slot)];
        std::vector<std::uint8_t> data;
        saved.used = platform::saveStorage().read(slot, data) &&
                     G_ReadSaveSummary(data.data(), data.size(), saved.summary);
    }
    savesOf_ = e.saveId;
    savesScanned_ = true;
    I_Printf("launcher: saves of %s read\n", e.title.c_str());
}

auto Launcher::savedGameName(const CatalogEntry& e, int slot) const -> std::string
{
    const SaveSummary& summary = saves_[static_cast<std::size_t>(slot)].summary;
    char map[16];
    if (e.mode == commercial)
        std::snprintf(map, sizeof(map), "MAP%02d", summary.map);
    else
        std::snprintf(map, sizeof(map), "E%dM%d", summary.episode, summary.map);
    return std::string(map) + ": " + summary.description; // (drawn in capitals)
}

auto Launcher::drawGameDetails(const Look& look, const std::string& backKey) -> void
{
    const CatalogEntry& e = entry();
    // Its pages, L/R.
    // (Its pages at the top as the game list's, the line under them; its
    // title under the line, what the page shows under it.)
    drawTabBar(look, {std::begin(kDetailsPages), std::end(kDetailsPages)}, detailsPage_,
               V_TopTabRowY());
    const std::string title = fit(look, e.title, V_UiWidth() - 24);
    drawText(look, (V_UiWidth() - textWidth(look, title)) / 2, listTop(), title, look.white);
    if (detailsPage_ == kDetailsProgress) {
        drawLevelsFinished(look, e);
        return;
    }
    if (detailsPage_ == kDetailsMaps) {
        drawMaps(look, e);
        return;
    }
    if (detailsPage_ == kDetailsMods) {
        drawMods(look, e);
        return;
    }
    if (detailsPage_ == kDetailsDemos) {
        drawDemos(look, e);
        return;
    }

    const std::string& dataDir = platform::fileSystem().dataDirectory();
    auto shortPath = [&dataDir](const std::string& path) {
        return path.compare(0, dataDir.size(), dataDir) == 0 ? path.substr(dataDir.size()) : path;
    };
    auto list = [&shortPath](const std::vector<std::string>& paths) {
        std::string text;
        for (const std::string& path : paths) {
            std::string name = shortPath(path);
            name = name.substr(name.find_last_of('/') + 1);
            text += (text.empty() ? "" : ", ") + name;
        }
        return text;
    };
    char map[16];
    if (e.mode == commercial)
        std::snprintf(map, sizeof(map), "MAP%02d", e.firstMap);
    else
        std::snprintf(map, sizeof(map), "E%dM%d", e.firstEpisode, e.firstMap);

    std::vector<std::pair<const char*, std::string>> rows;
    if (!e.version.empty())
        rows.emplace_back("VERSION", e.version);
    // (ABOUT: what it runs on, its version: not the file's name again)
    if (!e.detail.empty() && strcasecmp(e.detail.c_str(), list({e.iwad}).c_str()) != 0)
        rows.emplace_back("ABOUT", e.detail);
    if (!e.iwad.empty())
        rows.emplace_back("GAME FILE", shortPath(e.iwad));
    if (!e.levelPack.key.empty()) {
        // (Its files after its name: the rows are few.)
        std::vector<std::string> files = e.files;
        files.insert(files.end(), e.dehFiles.begin(), e.dehFiles.end());
        rows.emplace_back("MAPS", e.levelPack.title + " (" + list(files) + ")");
    } else {
        if (!e.files.empty())
            rows.emplace_back("MOD FILES", list(e.files));
        if (!e.dehFiles.empty())
            rows.emplace_back("PATCHES", list(e.dehFiles));
    }
    if (!e.mods.empty()) {
        std::string mods;
        for (const CatalogMod& m : e.mods)
            mods += (mods.empty() ? "" : ", ") + m.title;
        rows.emplace_back("MODS", mods);
    }
    rows.emplace_back("STATUS", e.needs             ? D_DescribeNeeds(e.needs)
                                : e.key == playing_ ? "CURRENTLY PLAYING"
                                                    : "READY TO PLAY");
    // (What starting it and its levels kept, to load faster: D_Cache.)
    char cached[40] = "NOTHING";
    if (cacheBytes_ > 0)
        std::snprintf(cached, sizeof cached, "%.1f MB",
                      static_cast<double>(cacheBytes_) / (1024.0 * 1024.0));
    if (cacheBytes_ > 0 && cacheLevels_ > 0)
        std::snprintf(cached + std::strlen(cached), sizeof cached - std::strlen(cached),
                      ", %d LEVEL%s", cacheLevels_, cacheLevels_ == 1 ? "" : "S");
    rows.emplace_back("CACHE", cached);
    int y = titledTop();
    for (const auto& [label, value] : rows) {
        drawText(look, 28, y, label, nullptr);
        const int x = 28 + 80;
        const bool warn = e.needs && std::string(label) == "STATUS";
        drawText(look, x, y, fit(look, value, V_UiWidth() - 12 - x), warn ? look.gold : look.white);
        y += kRowHeight;
    }
    // Where PLAY starts it: chosen here, played from here only. (The
    // cheats: in the game, OPTIONS: GAME.)
    std::string startNote;
    if (!e.needs) {
        y += kRowHeight / 2;
        const int x = 28 + 80;
        for (int row = 0; row < startRows(); ++row) {
            const bool selected = row == startRow_;
            if (selected)
                drawText(look, 18, y, ">", look.white);
            static const char* const kStartNames[] = {"LEVEL", "SKILL", "HARDCORE"};
            drawText(look, 28, y, kStartNames[startRowKind(row)], selected ? look.white : nullptr);
            drawText(look, x, y, fit(look, "< " + startValue(e, row) + " >", V_UiWidth() - 12 - x),
                     selected ? look.white : look.grey);
            y += kRowHeight;
        }
        startNote = startLevel_ == 0 ? std::string(startHardcore_ ? "NEW GAME: A HARDCORE RUN ON "
                                                                  : "NEW GAME STARTS ON ") +
                                           map
                    : startHardcore_ ? "A RUN: SAVED EACH LEVEL, GONE WHEN YOU DIE"
                                     : "STARTS THERE AT ONCE (PLAYED FROM HERE)";
    }
    const std::string note = preparing_ ? "STARTING TO MAKE THE CACHE..." : startNote;
    drawFooter(look, {note,
                      preparing_ ? Tone::Gold : Tone::Grey,
                      // (No CHANGE: the footer has no room, and the
                      // values' < > say it.)
                      {{V_ConfirmButton(), e.needs ? "" : "BOTS"},
                       {PadGlyph::Square, e.needs ? "" : "HOST"},
                       {PadGlyph::Triangle, e.needs ? "" : "CACHE"},
                       {V_BackButton(), "BACK"},
                       {PadGlyph::Start, e.needs ? "" : "PLAY"}}});
}

auto Launcher::drawLevelsFinished(const Look& look, const CatalogEntry& e) -> void
{
    const auto total = static_cast<int>(e.maps.size());
    const auto& shown = progressShown();
    auto finishedOf = [&shown, &e](int skill) {
        const auto& done = shown[static_cast<std::size_t>(skill)];
        return static_cast<int>(
            std::count_if(e.maps.begin(), e.maps.end(), [&done](const std::string& m) {
                return std::find(done.begin(), done.end(), m) != done.end();
            }));
    };
    int valueX = 28 + 80;
    for (const char* name : kSkillNames)
        valueX = std::max(valueX, 28 + textWidth(look, name) + 12);
    int y = titledTop();
    for (int skill = 0; skill < kRecordSkills; ++skill) {
        const bool selected = skill == finishedSkill_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, kSkillNames[skill], selected ? look.white : nullptr);
        const int done = finishedOf(skill);
        const std::string value = done == 0 ? "NONE"
                                  : done == total
                                      ? "ALL " + std::to_string(total)
                                      : std::to_string(done) + " OF " + std::to_string(total);
        drawText(look, valueX, y, value,
                 done == total && total > 0 ? look.gold
                 : selected                 ? look.white
                                            : look.grey);
        y += kRowHeight;
    }
    // The chosen skill's levels: a row an episode ("E1" and its maps'
    // numbers), or eight a row ("MAP" and theirs).
    y += kRowHeight / 2;
    const auto& done = shown[static_cast<std::size_t>(finishedSkill_)];
    const bool episodes = !e.maps.empty() && e.maps.front()[0] == 'E';
    const int columns = episodes ? 9 : 8;
    const int labelWidth = textWidth(look, episodes ? "E9" : "MAP") + 10;
    const int stride = (V_UiWidth() - 2 * 28 - labelWidth) / columns;
    int column = columns;
    char episode = 0;
    for (const std::string& map : e.maps) {
        const bool newEpisode = episodes && map[1] != episode;
        if (column == columns || newEpisode) {
            if (episode)
                y += kRowHeight;
            column = 0;
            if (y > footerTop() - kRowHeight)
                break; // (more than fit)
            drawText(look, 28, y, episodes ? map.substr(0, 2) : "MAP", nullptr);
        }
        episode = map[1];
        const bool finished = std::find(done.begin(), done.end(), map) != done.end();
        drawText(look, 28 + labelWidth + column * stride, y, map.substr(3),
                 finished ? look.white : look.grey);
        ++column;
    }
    if (e.maps.empty())
        drawText(look, 28, y, "NO LEVELS", look.grey);
    // Which (Triangle: the other), at the list's top right.
    const char* const kind = showHardcore_ ? "HARDCORE RUNS" : "NORMAL RUNS";
    drawText(look, V_UiWidth() - 12 - textWidth(look, kind), titledTop(), kind,
             showHardcore_ ? look.gold : look.grey);
    drawFooter(look, {showHardcore_ ? "LEVELS FINISHED IN A HARDCORE RUN"
                                    : "LEVEL SELECT AND CHEATS DO NOT COUNT",
                      Tone::Grey,
                      {{V_ConfirmButton(), e.needs ? "" : "PLAY"},
                       {PadGlyph::Triangle, showHardcore_ ? "NORMAL" : "HARDCORE"},
                       {V_BackButton(), "BACK"}}});
}

auto Launcher::drawDetails(const Look& look, const std::string& backKey) -> void
{
    const NetFound* g = detailsGame();
    if (!g) {
        drawText(look, 28, listTop(), "THIS GAME IS NO LONGER WAITING", look.gold);
        drawText(look, 28, listTop() + kRowHeight, "(IT STARTED, OR ITS HOST LEFT)", look.grey);
        drawFooter(look, {"", Tone::Grey, {{V_BackButton(), "BACK"}}});
        return;
    }
    const CatalogEntry* mine = entryForFound(*g);
    const std::string title = fit(look, g->info.title, V_UiWidth() - 24);
    drawText(look, (V_UiWidth() - textWidth(look, title)) / 2, tabsTop(), title, look.white);
    // A Chocolate Doom server says only which game: its host sets the
    // rest as the game starts.
    const std::string setByHost = "SET BY ITS HOST";
    const std::string where = g->address.empty() ? "NEARBY (AD-HOC)" : g->address;
    const std::pair<const char*, std::string> rows[] = {
        {"YOUR GAME",
         mine ? D_EntryTitle(*mine) + (mine->version.empty() ? "" : " (" + mine->version + ")")
              : "NOT INSTALLED"},
        {"MODE", g->chocolate ? setByHost : kModeNames[std::clamp(g->info.mode, 0, 2)]},
        {"SKILL", g->chocolate ? setByHost : kSkillNames[std::clamp(g->info.skill, 0, 4)]},
        {"START MAP", g->chocolate ? setByHost : foundMap(g->info)},
        {"SAVED GAME", g->chocolate    ? setByHost
                       : g->info.saved ? "CONTINUES \"" + upperCase(g->info.savedName) + "\""
                                       : "NEW GAME"},
        {"PLAYERS", std::to_string(g->joined) + " OF UP TO " + std::to_string(g->players)},
        {"HOST", g->chocolate
                     ? upperCase(g->version) + ", " + where
                     : (g->info.host.empty() ? std::string() : g->info.host + ", ") + where},
        {"PING", g->ping > 0 ? std::to_string(g->ping) + " MS" : "-"},
    };
    int y = listTop();
    for (const auto& [label, value] : rows) {
        drawText(look, 28, y, label, nullptr);
        const int x = 28 + 80;
        drawText(look, x, y, fit(look, value, V_UiWidth() - 12 - x),
                 !mine && std::string(label) == "YOUR GAME" ? nullptr : look.white);
        y += kRowHeight;
    }
    const bool risky = mine && !playsOriginalRules(*g);
    const std::string note = !savedNote_.empty() ? savedNote_
                             : g->chocolate && !g->protocolKnown
                                 ? "TOO OLD: NEEDS CHOCOLATE DOOM 3.0"
                             : risky ? "MAY GO OUT OF SYNC: " + portOf(*g) + " PLAYS ITS OWN RULES"
                             : mine  ? "YOU HAVE THIS GAME"
                                     : "NOT INSTALLED HERE: CANNOT BE JOINED";
    const bool canStart = mine != nullptr || emptyServer(*g);
    drawFooter(look, {note,
                      (mine && !risky) || !savedNote_.empty() ? Tone::Grey : Tone::Warn,
                      {{PadGlyph::Square, g->address.empty() ? "" : "SAVE SERVER"},
                       {V_BackButton(), "BACK"},
                       {PadGlyph::Start, "PLAY", {}, !canStart}}});
}

auto Launcher::startLevels(const CatalogEntry& e) const -> int
{
    return e.mode == commercial ? 32 : lastEpisode(e) * 9;
}

auto Launcher::changeStart(int shown, int turn) -> void
{
    const CatalogEntry& e = entry();
    const int row = startRowKind(shown);
    if (row == kStartSkill) {
        startSkill_ = ((startSkill_ + turn) % 5 + 5) % 5;
        return;
    }
    if (row == kStartHardcore) {
        startHardcore_ = !startHardcore_;
        return;
    }
    // From TITLE SCREEN, the level NEW GAME starts on first.
    const int count = startLevels(e) + 1;
    const int first = e.mode == commercial ? e.firstMap : (e.firstEpisode - 1) * 9 + e.firstMap;
    startLevel_ = startLevel_ == 0 && turn > 0 ? std::clamp(first, 1, count - 1)
                                               : ((startLevel_ + turn) % count + count) % count;
}

auto Launcher::startValue(const CatalogEntry& e, int shown) const -> std::string
{
    const int row = startRowKind(shown);
    if (row == kStartSkill)
        return kSkillNames[startSkill_];
    if (row == kStartHardcore)
        return startHardcore_ ? "ON" : "OFF";
    if (startLevel_ == 0)
        return "TITLE SCREEN";
    char name[16];
    if (e.mode == commercial)
        std::snprintf(name, sizeof(name), "MAP%02d", startLevel_);
    else
        std::snprintf(name, sizeof(name), "E%dM%d", (startLevel_ - 1) / 9 + 1,
                      (startLevel_ - 1) % 9 + 1);
    return name;
}

auto Launcher::startArguments(const CatalogEntry& e) const -> std::vector<std::string>
{
    if (startLevel_ == 0) // (HARDCORE: the run NEW GAME begins)
        return startHardcore_ ? std::vector<std::string>{"-hardcore"} : std::vector<std::string>{};
    std::vector<std::string> args{"-skill", std::to_string(startSkill_ + 1), "-warp"};
    if (e.mode == commercial) {
        args.push_back(std::to_string(startLevel_));
    } else {
        args.push_back(std::to_string((startLevel_ - 1) / 9 + 1));
        args.push_back(std::to_string((startLevel_ - 1) % 9 + 1));
    }
    if (startHardcore_)
        args.push_back("-hardcore");
    return args;
}

// Screen::GameDetails's buttons.
auto Launcher::handleGameDetails(const Input& in) -> const CatalogEntry*
{
    // A game's DETAILS: START plays it (Cross not: pressed twice
    // from the list, it would start the game), Square hosts
    // it (HOST A GAME: a network game), Cross its BOTS (offline with
    // bots),
    // Triangle makes its CACHE (what is kept already and still
    // of these files skipped, what changed made again; never
    // cleared: the LIMIT lets the oldest go). (Cross prepared
    // the cache once: pressed twice from the list to play, it
    // prepared instead. Triangle is not BACK here.)
    // GAME: up/down LEVEL, SKILL and HARDCORE, left/right changing them (for this
    // game, played from here only).
    const int page = in.down(platform::PadButton::RShoulder)   ? 1
                     : in.down(platform::PadButton::LShoulder) ? -1
                                                               : 0;
    if (page) {
        detailsPage_ = (detailsPage_ + page + kDetailsPageCount) % kDetailsPageCount;
        sound("DSPSTOP");
    }
    if (detailsPage_ == kDetailsProgress) {
        // PROGRESS: up/down, the skill shown; Triangle, the levels finished
        // or HARDCORE's.
        finishedSkill_ = std::clamp(finishedSkill_ + in.upDown, 0, kRecordSkills - 1);
        if (in.down(platform::PadButton::North)) {
            showHardcore_ = !showHardcore_;
            sound("DSPSTOP");
        }
    } else if (detailsPage_ == kDetailsMaps) {
        if (!page)
            handleMaps(in);
    } else if (detailsPage_ == kDetailsMods) {
        if (!page)
            handleMods(in);
    } else if (detailsPage_ == kDetailsDemos) {
        if (!page)
            if (const CatalogEntry* played = handleDemos(in))
                return played;
    } else if (!entry().needs) {
        startRow_ = std::clamp(startRow_ + in.upDown, 0, startRows() - 1);
        const int turn = in.down(platform::PadButton::Right)  ? 1
                         : in.down(platform::PadButton::Left) ? -1
                                                              : 0;
        if (turn) {
            changeStart(startRow_, turn);
            startRow_ = std::min(startRow_, startRows() - 1);
            sound("DSSTNMOV");
        }
    }
    if (in.down(in.cancel)) {
        screen_ = Screen::List;
    } else if (in.down(platform::PadButton::Start) && !entry().needs) {
        netArgs_ = startArguments(entry());
        showStarting(entry());
        return &entry();
    } else if (in.down(platform::PadButton::North) && !entry().needs &&
               detailsPage_ == kDetailsGame) {
        return &prepare(&entry());
    } else if (in.down(platform::PadButton::West) && !entry().needs &&
               detailsPage_ != kDetailsDemos) { // (there: DELETE)
        openMultiplayer(true);
        sound("DSPISTOL");
    } else if (in.down(in.confirm) && !entry().needs && detailsPage_ == kDetailsGame) {
        openMultiplayer(true, true); // BOTS: offline, with bots
        sound("DSPISTOL");
    }
    return nullptr;
}

} // namespace engine::launcher
