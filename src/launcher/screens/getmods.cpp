// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS: GET MODS: level packs and mods from the idgames
// archive (getmods/archive), fetched by the console itself: BEST, those
// checked to play here; SEARCH, the whole archive; MY MODS, those here
// already (to delete one). Cross: one's page; Start:
// fetched (HTTPS), unpacked into WADS/ (getmods/zip_install), and in the
// games' MAPS and MODS at once (the launcher looks at its files again:
// refreshCatalog).
//
#include "launcher/launcher_class.h"

#include "net/sha1.h"

namespace engine::launcher {

namespace {

// Where a mod's ZIP waits while it is fetched and unpacked.
std::string zipPath()
{
    return platform::fileSystem().saveDirectory() + "getmods.zip";
}

constexpr std::int64_t kZipMost = 60 * 1000 * 1000;
constexpr std::int64_t kAnswerMost = 1000 * 1000;

std::string hex(const Sha1Digest& digest)
{
    std::string text;
    for (const std::uint8_t b : digest) {
        char two[3];
        std::snprintf(two, sizeof(two), "%02x", b);
        text += two;
    }
    return text;
}

} // namespace

// A mod being fetched and unpacked, or a search being answered.
struct Launcher::GetJob
{
    enum class Stage
    {
        Search,
        Fetch,
        Unpack,
    };
    Stage stage = Stage::Search;
    ArchiveMod mod;
    std::size_t mirror = 0; // of kArchiveMirrors
    std::unique_ptr<HttpGet> get;
    std::string answer; // (Search)
    std::unique_ptr<platform::File> zip;
    Sha1 sha;
    std::unique_ptr<ZipInstall> install;
    bool stopArmed = false;
};

Launcher::GetMods::GetMods() = default;
Launcher::GetMods::~GetMods() = default;

auto Launcher::openGetMods() -> void
{
    screen_ = Screen::GetMods;
    if (getMods_.checked.empty())
        getMods_.checked = CheckedMods();
    getMods_.note.clear();
    getMods_.page = false;
    // What is here already, by its folder's name: in WADS/, or in a folder
    // of mods there.
    getMods_.here.clear();
    auto& files = platform::fileSystem();
    for (const std::string& top : files.list(files.dataDirectory())) {
        if (top.back() != '/')
            continue;
        getMods_.here.insert(upperCase(top.substr(0, top.size() - 1)));
        for (const std::string& in : files.list(files.dataDirectory() + top))
            if (in.back() == '/')
                getMods_.here.insert(upperCase(in.substr(0, in.size() - 1)));
    }
    listMyMods();
}

// What is in WADS/ besides the games: the catalogue's packs and mods, and
// what was fetched since it was made.
auto Launcher::listMyMods() -> void
{
    auto& files = platform::fileSystem();
    const std::string& data = files.dataDirectory();
    getMods_.mine.clear();
    const auto add = [&](const std::string& title, const std::string& kind, const std::string& key,
                         const std::string& file) {
        if (file.compare(0, data.size(), data) != 0)
            return;
        MyMod m;
        m.title = title;
        m.kind = kind;
        m.path = file.substr(data.size());
        const std::size_t slash = m.path.rfind('/');
        if (slash != std::string::npos)
            m.path.resize(slash + 1);
        if (!files.exists(data + m.path)) // (deleted since)
            return;
        if (m.path.back() == '/') {
            for (const auto& e : files.listWithSizes(data + m.path))
                m.size += std::max<std::int64_t>(e.size, 0);
        } else {
            m.size = std::max<std::int64_t>(files.fileSize(data + m.path), 0);
        }
        for (const auto& [game, e] : plain_)
            if (!key.empty() && (modChoices_.maps(game) == key || modChoices_.isOn(game, key)))
                m.on += (m.on.empty() ? "" : ", ") + e.title;
        getMods_.mine.push_back(std::move(m));
    };
    for (const CatalogMaps& m : catalog_.maps)
        if (!m.files.empty())
            add(m.title, m.detail, m.key, m.files.front());
    for (const CatalogMod& m : catalog_.mods)
        if (!m.files.empty())
            add(m.title, "MOD", m.key, m.files.front());
    std::sort(getMods_.mine.begin(), getMods_.mine.end(),
              [](const MyMod& a, const MyMod& b) { return a.title < b.title; });
}

auto Launcher::getModsCount() const -> int
{
    return static_cast<int>(getMods_.tab == kGetMine ? getMods_.mine.size() : getModsList().size());
}

auto Launcher::playMod(const std::string& where) -> const CatalogEntry*
{
    const std::string& data = platform::fileSystem().dataDirectory();
    const auto isIt = [&](const std::vector<std::string>& files) {
        if (files.empty() || files.front().compare(0, data.size(), data) != 0)
            return false;
        std::string path = files.front().substr(data.size());
        if (const std::size_t slash = path.rfind('/'); slash != std::string::npos)
            path.resize(slash + 1);
        if (strcasecmp(path.c_str(), where.c_str()) == 0)
            return true;
        if (path.back() == '/')
            path.pop_back();
        return strcasecmp(path.substr(path.rfind('/') + 1).c_str(), where.c_str()) == 0;
    };
    // The game: the one chosen in the list, else the one it was made for,
    // else the first it goes on.
    const auto gameFor = [this](const std::string& home,
                                const std::function<bool(const CatalogEntry&)>& fits) {
        for (const std::string& key : {entry().key, home})
            if (const auto game = plain_.find(key); game != plain_.end() && fits(game->second))
                return key;
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (fits(plainOf(e->key)))
                    return e->key;
        return std::string();
    };
    std::string game, title;
    for (const CatalogMaps& m : catalog_.maps)
        if (game.empty() && isIt(m.files)) {
            game = gameFor(m.home, [&m](const CatalogEntry& e) { return D_MapsFit(m, e); });
            title = m.title;
            if (!game.empty())
                modChoices_.setMaps(game, m.key);
        }
    for (const CatalogMod& m : catalog_.mods)
        if (game.empty() && isIt(m.files)) {
            game = gameFor(m.home, [&m](const CatalogEntry& e) { return D_ModFits(m, e); });
            title = m.title;
            if (!game.empty())
                modChoices_.set(game, m.key, true);
        }
    if (game.empty()) {
        getMods_.note =
            title.empty() ? "THE LAUNCHER DOES NOT KNOW IT" : "YOU HAVE NO GAME IT GOES ON";
        getMods_.good = false;
        return nullptr;
    }
    modChoices_.save();
    applyChoices(game);
    if (getMods_.online)
        platform::network()->disconnect();
    getMods_.online = false;
    const CatalogEntry* chosen = editable(game);
    I_Printf("get mods: %s played on %s\n", title.c_str(), plainOf(game).title.c_str());
    netArgs_.clear();
    showStarting(*chosen);
    return chosen;
}

// One mod's folder with what is in it, or its file. (A folder in it stays,
// and so does the mod's then: none of its own has any.)
auto Launcher::deleteMyMod(const MyMod& mod) -> void
{
    auto& files = platform::fileSystem();
    const std::string path = files.dataDirectory() + mod.path;
    const std::string title = mod.title; // (`mod` is in the list made again)
    const std::string folder = mod.path;
    bool gone = true;
    if (folder.back() == '/')
        for (const std::string& name : files.list(path))
            if (name.back() != '/')
                gone = files.remove(path + name) && gone;
    gone = files.remove(path) && gone;
    I_Printf("get mods: %s deleted%s\n", folder.c_str(), gone ? "" : ", but not all of it");
    const std::string name = folder.back() == '/' ? folder.substr(0, folder.size() - 1) : folder;
    getMods_.here.erase(upperCase(name.substr(name.rfind('/') + 1)));
    getMods_.note = title + (gone ? " IS GONE" : ": NOT ALL OF IT COULD BE DELETED");
    getMods_.good = gone;
    filesChanged_ = true;
    refreshCatalog();
    listMyMods();
}

auto Launcher::getModsList() const -> const std::vector<ArchiveMod>&
{
    static const std::vector<ArchiveMod> kNone;
    return getMods_.tab == kGetBest     ? getMods_.checked
           : getMods_.tab == kGetSearch ? getMods_.found
                                        : kNone;
}

auto Launcher::isHere(const ArchiveMod& m) const -> bool
{
    return getMods_.here.count(upperCase(m.folder())) != 0;
}

auto Launcher::getModsOnline(platform::PadButton cancel) -> bool
{
    if (getMods_.online)
        return true;
    getMods_.online = bringUpWifi(cancel);
    if (!getMods_.online)
        getMods_.note = "NO WI-FI CONNECTION";
    return getMods_.online;
}

auto Launcher::searchMods(platform::PadButton cancel) -> void
{
    // As it is typed, the checked ones with it in their title or author's
    // name; then the whole archive is asked.
    const int before = getMods_.tab;
    const std::vector<ArchiveMod> had = getMods_.found;
    getMods_.tab = kGetSearch;
    getMods_.row[kGetSearch] = 0;
    getMods_.note.clear();
    const auto matching = [this](const std::string& typed) {
        const std::string wanted = upperCase(typed);
        getMods_.found.clear();
        getMods_.row[kGetSearch] = 0;
        if (wanted.find_first_not_of(' ') == std::string::npos)
            return;
        for (const ArchiveMod& m : getMods_.checked)
            if (upperCase(m.title).find(wanted) != std::string::npos ||
                upperCase(m.author).find(wanted) != std::string::npos)
                getMods_.found.push_back(m);
    };
    std::string words;
    getMods_.typing = true;
    const bool typed =
        typeText("SEARCH BY TITLE", words, 40, platform::Input::TextKind::Any, matching);
    getMods_.typing = false;
    if (!typed || words.find_first_not_of(' ') == std::string::npos) {
        getMods_.tab = before;
        getMods_.found = had;
        return;
    }
    getMods_.words = words;
    if (words.size() - static_cast<std::size_t>(std::count(words.begin(), words.end(), ' ')) < 3) {
        // (The archive answers nothing shorter; the checked ones are shown.)
        getMods_.note = "THE ARCHIVE WANTS 3 LETTERS OR MORE";
        getMods_.good = false;
        return;
    }
    if (!getModsOnline(cancel))
        return;
    I_Printf("get mods: searching for %s\n", words.c_str());
    auto job = std::make_unique<GetJob>();
    GetJob* const j = job.get();
    job->get = std::make_unique<HttpGet>(
        platform::network()->connect(kArchiveHost, 443, true), kArchiveHost, SearchTarget(words),
        [j](const char* data, std::size_t size) {
            j->answer.append(data, size);
            return true;
        },
        kAnswerMost);
    getMods_.job = std::move(job);
}

auto Launcher::fetchMod(const ArchiveMod& mod, platform::PadButton cancel) -> void
{
    getMods_.note.clear();
    if (!getModsOnline(cancel))
        return;
    auto job = std::make_unique<GetJob>();
    job->stage = GetJob::Stage::Fetch;
    job->mod = mod;
    getMods_.job = std::move(job);
    fetchFromMirror();
}

// The job's ZIP, from its mirror (the next one, if there was trouble).
auto Launcher::fetchFromMirror() -> void
{
    GetJob& j = *getMods_.job;
    const ArchiveMirror& from = kArchiveMirrors[j.mirror];
    j.get.reset();
    j.zip = platform::fileSystem().open(zipPath(), platform::File::Mode::Write);
    j.sha = Sha1();
    std::string target = from.path;
    for (const char c : j.mod.file) // (its folders' slashes stay)
        target += c == '/' ? std::string("/") : UrlEncoded(std::string(1, c));
    I_Printf("get mods: %s from %s\n", j.mod.file.c_str(), from.host);
    GetJob* const job = &j;
    j.get = std::make_unique<HttpGet>(
        platform::network()->connect(from.host, 443, true), from.host, target,
        [job](const char* data, std::size_t size) {
            job->sha.update(data, size);
            return job->zip && job->zip->write(data, size) == size;
        },
        kZipMost);
}

// The job over: what is said of it.
auto Launcher::endGetJob(const std::string& note, bool good) -> void
{
    getMods_.job.reset();
    platform::fileSystem().remove(zipPath());
    getMods_.note = note;
    getMods_.good = good;
    sound(good ? "DSITEMUP" : "DSOOF");
    if (!good)
        I_Printf("get mods: %s\n", note.c_str());
}

// The job goes on, for a moment.
auto Launcher::pollGetJob() -> void
{
    GetJob& j = *getMods_.job;
    platform::system().noteActivity();
    if (j.stage == GetJob::Stage::Search) {
        const HttpGet::State state = j.get->poll(60000);
        if (state == HttpGet::State::Working)
            return;
        if (state == HttpGet::State::Failed) {
            endGetJob("THE ARCHIVE: " + j.get->error(), false);
            return;
        }
        getMods_.row[kGetSearch] = 0;
        const bool read = ReadSearch(j.answer, getMods_.checked, getMods_.found);
        const auto count = static_cast<int>(getMods_.found.size());
        getMods_.job.reset();
        getMods_.good = read && count > 0;
        getMods_.note = !read ? "THE ARCHIVE'S ANSWER COULD NOT BE READ"
                        : count == 0
                            ? "NOTHING FOUND FOR " + upperCase(getMods_.words)
                            : std::to_string(count) + " FOUND FOR " + upperCase(getMods_.words);
        I_Printf("get mods: %d found\n", count);
        return;
    }
    if (j.stage == GetJob::Stage::Fetch) {
        const HttpGet::State state = j.get->poll(120000);
        if (state == HttpGet::State::Working)
            return;
        j.zip.reset();
        if (state == HttpGet::State::Failed) {
            const std::string why = j.get->error();
            I_Printf("get mods: %s: %s\n", kArchiveMirrors[j.mirror].host, why.c_str());
            if (platform::fileSystem().freeBytes(zipPath()) != 0 && why != "TOO BIG" &&
                ++j.mirror < std::size(kArchiveMirrors))
                fetchFromMirror();
            else
                endGetJob("NOT FETCHED: " + why, false);
            return;
        }
        // (Not the file that was checked: a newer one, most likely. It is
        // looked at as any other then.)
        if (j.mod.checked && hex(j.sha.finish()) != j.mod.sha1)
            I_Printf("get mods: %s is not the file that was checked\n", j.mod.file.c_str());
        j.get.reset();
        std::string title = j.mod.title;
        title.erase(std::remove(title.begin(), title.end(), '#'), title.end());
        j.install = std::make_unique<ZipInstall>(zipPath(), j.mod.folder(), title);
        j.stage = GetJob::Stage::Unpack;
        return;
    }
    const ZipInstall::State state = j.install->step(120000);
    if (state == ZipInstall::State::Working)
        return;
    if (state == ZipInstall::State::Failed) {
        endGetJob(j.install->error(), false);
        return;
    }
    const std::string title = upperCase(j.mod.title);
    getMods_.here.insert(upperCase(j.mod.folder()));
    ++getMods_.taken;
    getMods_.job.reset(); // (its files let go of)
    filesChanged_ = true;
    refreshCatalog(); // (in the games' MAPS and MODS from now on)
    listMyMods();
    endGetJob("YOU GOT " + title + "! " + button(PadGlyph::Start) + " PLAYS IT", true);
}

// Text over lines no wider than `width`.
auto Launcher::wrapped(const Look& look, const std::string& text, int width)
    -> std::vector<std::string>
{
    std::vector<std::string> lines;
    std::string line;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        const std::string word = text.substr(at, end - at);
        at = end + 1;
        const std::string longer = line.empty() ? word : line + " " + word;
        if (line.empty() || textWidth(look, longer) <= width) {
            line = longer;
        } else {
            lines.push_back(line);
            line = word;
        }
    }
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

auto Launcher::drawGetPage(const Look& look, const ArchiveMod& m) -> void
{
    constexpr int kLeft = 12;
    int y = 6;
    drawText(look, kLeft, y, fit(look, upperCase(m.title), SCREENWIDTH - 2 * kLeft), look.gold);
    y += 14;
    const auto row = [&](const char* name, const std::string& value, const std::uint8_t* colour) {
        drawText(look, kLeft, y, name, look.grey);
        drawText(look, kLeft + 62, y, fit(look, value, SCREENWIDTH - 2 * kLeft - 62), colour);
        y += kRowHeight;
    };
    char rating[32] = "NONE YET";
    if (m.votes > 0)
        std::snprintf(rating, sizeof(rating), "%.1f OF 5 (%d VOTES)", m.rating, m.votes);
    row("BY", m.author.empty() ? "?" : upperCase(m.author), look.white);
    row("YEAR", m.year ? std::to_string(m.year) : "?", look.white);
    row("RATING", rating, look.white);
    row("SIZE", megabytes(m.size), look.white);
    if (m.checked) {
        row("FOR",
            (m.game == "doom" ? "DOOM, " : "DOOM II, ") + std::to_string(m.maps) +
                (m.maps == 1 ? " LEVEL" : " LEVELS"),
            look.white);
        row("PSP", "CHECKED: ITS LEVELS LOAD", look.gold);
    } else {
        row("PSP", "NOT TESTED: IT MAY NOT WORK", nullptr);
    }
    y += 4;
    for (const std::string& line : wrapped(look, upperCase(m.about), SCREENWIDTH - 2 * kLeft)) {
        if (y + kRowHeight > kFooterTop)
            break;
        drawText(look, kLeft, y, line, look.grey);
        y += kRowHeight;
    }
}

auto Launcher::drawGetMods(const Look& look) -> void
{
    const std::vector<ArchiveMod>& list = getModsList();
    int& at = getMods_.row[getMods_.tab];
    at = std::clamp(at, 0, std::max(0, getModsCount() - 1));
    const ArchiveMod* chosen = list.empty() ? nullptr : &list[static_cast<std::size_t>(at)];
    if (getMods_.page && chosen) {
        drawGetPage(look, *chosen);
    } else {
        const std::string heading = "GET MODS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        drawTabBar(look, {"BEST", "SEARCH", "MY MODS"}, getMods_.tab);
        if (getMods_.tab == kGetMine) {
            drawMyMods(look);
            return;
        }
        if (list.empty()) {
            drawText(look, 28, kListTop + kRowHeight * 2, "THE WHOLE IDGAMES ARCHIVE, BY TITLE",
                     nullptr);
            drawText(look, 28, kListTop + kRowHeight * 4,
                     getMods_.typing ? button(PadGlyph::Start) + " ASKS IT FOR WHAT YOU TYPE"
                                     : button(PadGlyph::Square) + " TYPES WHAT TO LOOK FOR",
                     look.grey);
        }
        // Title, then its levels (if known) and rating.
        const int ratingEnd = SCREENWIDTH - 12, mapsEnd = ratingEnd - 30;
        const int rows = kVisibleRows;
        const int top =
            std::clamp(at - rows + 3, 0, std::max(0, static_cast<int>(list.size()) - rows));
        for (int i = top; i < static_cast<int>(list.size()) && i < top + rows; ++i) {
            const ArchiveMod& m = list[static_cast<std::size_t>(i)];
            const int y = kListTop + (i - top) * kRowHeight;
            const bool selected = i == at;
            char rating[8] = "-";
            if (m.votes > 0)
                std::snprintf(rating, sizeof(rating), "%.1f", m.rating);
            const std::string state =
                isHere(m)   ? "HAVE IT"
                : m.checked ? std::to_string(m.maps) + (m.maps == 1 ? " MAP" : " MAPS")
                            : "NOT TESTED";
            if (selected)
                drawText(look, 8, y, ">", look.white);
            drawText(look, ratingEnd - textWidth(look, rating), y, rating,
                     selected ? look.white : look.grey);
            const int stateX = mapsEnd - textWidth(look, state);
            drawText(look, stateX, y, state, isHere(m) ? look.gold : look.grey);
            drawText(look, 18, y, fit(look, upperCase(m.title), stateX - 8 - 18),
                     selected ? look.white : nullptr);
        }
    }
    Footer footer;
    const bool get = chosen && !getMods_.job;
    if (getMods_.job) {
        const GetJob& j = *getMods_.job;
        int percent = 0;
        if (j.stage == GetJob::Stage::Search) {
            footer.note = "ASKING THE ARCHIVE...";
        } else if (j.stage == GetJob::Stage::Fetch) {
            const std::int64_t whole = j.get->length() > 0 ? j.get->length() : j.mod.size;
            percent =
                whole > 0
                    ? static_cast<int>(std::min<std::int64_t>(j.get->got() * 100 / whole, 100))
                    : 0;
            footer.note = j.get->got()
                              ? "FETCHING: " + megabytes(j.get->got()) + " OF " + megabytes(whole)
                              : "CONNECTING...";
        } else {
            percent = j.install->percent();
            footer.note =
                percent < 100 ? "UNPACKING: " + std::to_string(percent) + "%" : "LOOKING AT IT...";
        }
        if (j.stopArmed)
            footer.note = button(V_BackButton()) + " AGAIN STOPS IT";
        footer.tone = j.stopArmed ? Tone::Warn : Tone::Gold;
        if (j.stage != GetJob::Stage::Search) {
            const int lit = nearest(look.playpal, 240, 184, 64);
            const int unlit = nearest(look.playpal, 60, 50, 45);
            const int full = (SCREENWIDTH - 2 * kFooterEdge) * percent / 100;
            for (int y = kFooterTop - 4; y < kFooterTop - 1; ++y)
                for (int x = 0; x < SCREENWIDTH - 2 * kFooterEdge; ++x)
                    screens[0][y * SCREENWIDTH + kFooterEdge + x] =
                        static_cast<std::uint8_t>(x < full ? lit : unlit);
        }
        footer.hints = {{V_BackButton(), "STOP"}};
    } else {
        footer.note = !status_.empty()           ? status_
                      : !getMods_.note.empty()   ? getMods_.note
                      : getMods_.page            ? ""
                      : getMods_.tab == kGetBest ? "THE BEST RATED: ALL CHECKED TO LOAD HERE"
                      : chosen                   ? "FOR " + upperCase(getMods_.words)
                                                 : "";
        footer.tone = !getMods_.note.empty() && status_.empty()
                          ? (getMods_.good ? Tone::Gold : Tone::Warn)
                          : Tone::Grey;
        footer.hints = {{V_ConfirmButton(), getMods_.page ? "" : "INFO", "", !chosen},
                        {PadGlyph::Square, getMods_.page ? "" : "SEARCH"},
                        {V_BackButton(), "BACK"},
                        {PadGlyph::Start, get ? (isHere(*chosen) ? "PLAY" : "GET IT") : ""}};
    }
    drawFooter(look, footer);
}

auto Launcher::drawMyMods(const Look& look) -> void
{
    const std::vector<MyMod>& mine = getMods_.mine;
    const int at = getMods_.row[kGetMine];
    if (mine.empty()) {
        drawText(look, 28, kListTop + kRowHeight * 2, "NO LEVEL PACKS OR MODS YET", look.grey);
        drawText(look, 28, kListTop + kRowHeight * 4, "BEST AND SEARCH HAVE SOME", nullptr);
    }
    std::int64_t total = 0;
    for (const MyMod& m : mine)
        total += m.size;
    const int right = SCREENWIDTH - 12;
    const int top =
        std::clamp(at - kVisibleRows + 3, 0,
                   std::max(0, static_cast<int>(mine.size()) - static_cast<int>(kVisibleRows)));
    for (int i = top; i < static_cast<int>(mine.size()) && i < top + kVisibleRows; ++i) {
        const MyMod& m = mine[static_cast<std::size_t>(i)];
        const int y = kListTop + (i - top) * kRowHeight;
        const bool selected = i == at;
        if (selected)
            drawText(look, 8, y, ">", look.white);
        const std::string size = megabytes(m.size);
        drawText(look, right - textWidth(look, size), y, size, selected ? look.white : look.grey);
        const int kindX = right - 58 - textWidth(look, m.kind);
        drawText(look, kindX, y, m.kind, look.grey);
        drawText(look, 18, y, fit(look, m.title, kindX - 8 - 18), selected ? look.white : nullptr);
    }
    const bool armed = getMods_.armed == at && !mine.empty();
    const MyMod* chosen = mine.empty() ? nullptr : &mine[static_cast<std::size_t>(at)];
    Footer footer;
    footer.note =
        armed                    ? button(PadGlyph::Square) + " AGAIN DELETES " + chosen->title
        : !getMods_.note.empty() ? getMods_.note
        : !chosen                ? ""
        : !chosen->on.empty()    ? "ON: " + chosen->on
        : chosen->kind == "NEW"
            ? "CHOOSE IT IN A GAME'S INFO ONCE BACK"
            : "NOT ON: A GAME'S INFO, " + std::string(chosen->kind == "MOD" ? "MODS" : "MAPS");
    footer.tone = armed                   ? Tone::Warn
                  : getMods_.note.empty() ? Tone::Grey
                  : getMods_.good         ? Tone::Gold
                                          : Tone::Warn;
    footer.hints = {{PadGlyph::Square, "DELETE", "", !chosen},
                    {V_BackButton(), "BACK"},
                    {PadGlyph::Start, chosen ? "PLAY" : ""}};
    drawFooter(look, footer);
}

// MY MODS' buttons: Start plays the one chosen; Square, and Square again,
// deletes it.
auto Launcher::handleMyMods(const Input& in) -> const CatalogEntry*
{
    if (getMods_.mine.empty())
        return nullptr;
    const int at =
        std::clamp(getMods_.row[kGetMine], 0, static_cast<int>(getMods_.mine.size()) - 1);
    if (in.down(platform::PadButton::Start))
        return playMod(getMods_.mine[static_cast<std::size_t>(at)].path);
    if (!in.down(platform::PadButton::West))
        return nullptr;
    getMods_.note.clear();
    if (getMods_.armed != at) {
        getMods_.armed = at;
        return nullptr;
    }
    getMods_.armed = -1;
    deleteMyMod(getMods_.mine[static_cast<std::size_t>(at)]);
    sound("DSBAREXP");
    return nullptr;
}

// Screen::GetMods's buttons, and the job's turn.
auto Launcher::handleGetMods(const Input& in) -> const CatalogEntry*
{
    if (getMods_.job) {
        if (in.back && (getMods_.job->stage == GetJob::Stage::Search || getMods_.job->stopArmed)) {
            endGetJob("STOPPED", false);
            return nullptr;
        }
        if (in.back)
            getMods_.job->stopArmed = true;
        pollGetJob();
        return nullptr;
    }
    const std::vector<ArchiveMod>& list = getModsList();
    const int count = getModsCount();
    int& at = getMods_.row[getMods_.tab];
    if (in.upDown && count) {
        at = std::clamp(at + in.upDown, 0, count - 1);
        getMods_.note.clear();
        getMods_.armed = -1;
    }
    // (A page at a time: the list is long.)
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    if (turn && count)
        at = std::clamp(at + turn * (kVisibleRows - 1), 0, count - 1);
    const int tabTurn = in.down(platform::PadButton::RShoulder)   ? 1
                        : in.down(platform::PadButton::LShoulder) ? kGetTabs - 1
                                                                  : 0;
    if (tabTurn && !getMods_.page) {
        getMods_.tab = (getMods_.tab + tabTurn) % kGetTabs;
        getMods_.note.clear();
        getMods_.armed = -1;
    } else if (getMods_.tab == kGetMine && !in.back) {
        return handleMyMods(in);
    } else if (in.down(platform::PadButton::West) && !getMods_.page) {
        searchMods(in.cancel);
    } else if (in.down(platform::PadButton::Start) && !list.empty()) {
        const ArchiveMod& chosen = list[static_cast<std::size_t>(at)];
        if (isHere(chosen))
            return playMod(chosen.folder());
        fetchMod(chosen, in.cancel);
    } else if (in.down(in.confirm) && !getMods_.page && !list.empty()) {
        getMods_.page = true;
    } else if (in.back) {
        if (getMods_.page) {
            getMods_.page = false;
            return nullptr;
        }
        if (getMods_.online)
            platform::network()->disconnect();
        getMods_.online = false;
        screen_ = Screen::Options;
    }
    return nullptr;
}

} // namespace engine::launcher
