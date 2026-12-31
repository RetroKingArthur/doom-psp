// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS: GET MODS: level packs and mods from the idgames
// archive (getmods/archive), fetched by the console itself: BEST, those
// checked to play here; SEARCH, the whole archive; MY MODS, those here
// already (to play or delete one); ADD MODS (screens/addmods). Cross: one's page, with its picture;
// Start: fetched (HTTPS), unpacked into WADS/ (getmods/zip_install), and in
// the games' MAPS and MODS at once (the launcher looks at its files again:
// refreshCatalog). All of that goes on while the player looks around
// (getmods/worker, getmods/tasks), one mod after the other.
//
#include "render/v_art.h"
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::openGetMods() -> void
{
    screen_ = Screen::GetMods;
    if (getMods_.checked.empty())
        getMods_.checked = CheckedMods();
    getMods_.note.clear();
    getMods_.page = false;
    getMods_.stopArmed = false;
    uploadNote_.clear();
    RemoveUnfinishedDownload();
    getMods_.worker.open();
    loadSounds({"DSPSTOP", "DSTINK", "DSPISTOL", "DSSWTCHX", "DSITEMUP", "DSOOF"});
    // (For the pictures; meanwhile the list is there. Nothing is said if it
    // does not connect: START and SEARCH ask for it then.)
    I_WifiPrepare();
    listModsHere();
    listMyMods();
    getMods_.filtering = false;
    filterMods();
}

auto Launcher::listModsHere() -> void
{
    // What is here already, by its folder's name: in WADS/, or in a folder
    // of mods there. (A folder whose WADs are gone: to be had again.)
    getMods_.here.clear();
    auto& files = platform::fileSystem();
    const std::string& data = files.dataDirectory();
    const auto look = [&](const std::string& folder, const std::vector<std::string>& names) {
        const std::string name = folder.substr(0, folder.size() - 1);
        if (std::any_of(names.begin(), names.end(), [](const std::string& n) {
                return n.size() > 4 && strcasecmp(n.c_str() + n.size() - 4, ".wad") == 0;
            }))
            getMods_.here.insert(upperCase(name.substr(name.rfind('/') + 1)));
    };
    for (const std::string& top : files.list(data)) {
        if (top.back() != '/')
            continue;
        const std::vector<std::string> names = files.list(data + top);
        look(top, names);
        for (const std::string& in : names)
            if (in.back() == '/')
                look(top + in, files.list(data + top + in));
    }
}

auto Launcher::modFilter() -> ModFilter
{
    const auto& s = M_Settings();
    return {std::clamp(s.mods_game, 0, 2),  std::clamp(s.mods_length, 0, 4),
            std::clamp(s.mods_years, 0, 3), std::clamp(s.mods_show, 0, 1),
            std::clamp(s.mods_sort, 0, 3),  std::clamp(s.mods_type, 0, 2)};
}

auto Launcher::filterMods() -> void
{
    GetMods& g = getMods_;
    int& at = g.row[kGetBest];
    const int chosen =
        at < static_cast<int>(g.best.size()) ? g.best[static_cast<std::size_t>(at)].id : 0;
    const ModFilter filter = modFilter();
    g.best = Filtered(g.checked, filter, [this](const ArchiveMod& m) { return isHere(m); });
    at = 0;
    for (std::size_t i = 0; i < g.best.size(); ++i)
        if (g.best[i].id == chosen)
            at = static_cast<int>(i);
    // SEARCH's and MY MODS': by TYPE only (what else is known of them).
    g.shownFound.clear();
    for (const ArchiveMod& m : g.found)
        if (filter.shows(ArchiveHasLevels(m), ArchiveHasGameplay(m)))
            g.shownFound.push_back(m);
    g.mine.clear();
    for (const MyMod& m : g.mineAll)
        if (filter.shows(m.pack, !m.pack))
            g.mine.push_back(m);
    for (const int tab : {kGetSearch, kGetMine})
        g.row[tab] = std::clamp(g.row[tab], 0, std::max(0, getModsCountOf(tab) - 1));
}

auto Launcher::filterRows() const -> std::vector<FilterRow>
{
    // (BEST's are all level packs the archive checked: the rest go by what
    // is known of each; SEARCH's and MY MODS', only what they are.)
    const ModFilter f = modFilter();
    std::vector<FilterRow> rows{{"TYPE", ModFilter::kTypes[f.type]}};
    if (getMods_.tab == kGetBest) {
        rows.push_back({"GAME", ModFilter::kGames[f.game]});
        rows.push_back({"LENGTH", ModFilter::kLengths[f.length]});
        rows.push_back({"YEAR", ModFilter::kYears[f.years]});
        rows.push_back({"SHOW", ModFilter::kShows[f.show]});
        rows.push_back({"SORT BY", ModFilter::kSorts[f.sort]});
    }
    return rows;
}

// FILTER open: up and down choose, left and right change; the list behind
// follows.
auto Launcher::handleModFilter(const Input& in) -> void
{
    GetMods& g = getMods_;
    const int rows = static_cast<int>(filterRows().size());
    g.filterRow = std::clamp(g.filterRow + in.upDown, 0, rows - 1);
    const int change = in.down(platform::PadButton::Right)  ? 1
                       : in.down(platform::PadButton::Left) ? -1
                                                            : 0;
    if (change) {
        const ModFilter f = modFilter();
        const auto turn = [change](int value, std::size_t names) {
            const int count = static_cast<int>(names);
            return (value + change + count) % count;
        };
        auto& s = M_EditSettings();
        if (g.filterRow == 0)
            s.mods_type = turn(f.type, std::size(ModFilter::kTypes));
        else if (g.filterRow == 1)
            s.mods_game = turn(f.game, std::size(ModFilter::kGames));
        else if (g.filterRow == 2)
            s.mods_length = turn(f.length, std::size(ModFilter::kLengths));
        else if (g.filterRow == 3)
            s.mods_years = turn(f.years, std::size(ModFilter::kYears));
        else if (g.filterRow == 4)
            s.mods_show = turn(f.show, std::size(ModFilter::kShows));
        else
            s.mods_sort = turn(f.sort, std::size(ModFilter::kSorts));
        filterMods();
        if (g.filterRow == 5)
            g.row[kGetBest] = 0; // (in another order: from its top)
        sound("DSPSTOP");
    }
    if (in.down(in.confirm) || in.down(in.cancel) || in.down(platform::PadButton::West) ||
        in.down(platform::PadButton::Select)) {
        g.filtering = false;
        sound("DSPISTOL");
    }
}

// What is in WADS/ besides the games: the catalogue's packs and mods, and
// what was fetched since it was made.
auto Launcher::listMyMods() -> void
{
    auto& files = platform::fileSystem();
    const std::string& data = files.dataDirectory();
    getMods_.mineAll.clear();
    getMods_.mineSizes.clear(); // (as they are shown: mineSize)
    const auto add = [&](const std::string& title, const std::string& kind, const std::string& key,
                         const std::string& file, bool pack) {
        if (file.compare(0, data.size(), data) != 0)
            return;
        MyMod m;
        m.title = title;
        m.kind = kind;
        m.pack = pack;
        m.path = file.substr(data.size());
        const std::size_t slash = m.path.rfind('/');
        if (slash != std::string::npos)
            m.path.resize(slash + 1);
        if (!files.exists(data + m.path)) // (deleted since)
            return;
        for (const auto& [game, e] : plain_)
            if (!key.empty() && (modChoices_.maps(game) == key || modChoices_.isOn(game, key)))
                m.on += (m.on.empty() ? "" : ", ") + e.title;
        getMods_.mineAll.push_back(std::move(m));
    };
    for (const CatalogMaps& m : catalog_.maps)
        if (!m.files.empty())
            add(m.title, m.detail, m.key, m.files.front(), true);
    for (const CatalogMod& m : catalog_.mods)
        if (!m.files.empty())
            add(m.title, "MOD", m.key, m.files.front(), false);
    // (A pack whose game is not here is a line of the list, greyed.)
    for (const CatalogGroup& group : catalog_.groups)
        for (const CatalogEntry& e : group.entries)
            if (e.needs && !e.files.empty())
                add(e.title, "NEEDS A GAME", "", e.files.front(), true);
    std::sort(getMods_.mineAll.begin(), getMods_.mineAll.end(),
              [](const MyMod& a, const MyMod& b) { return a.title < b.title; });
    filterMods();
}

auto Launcher::mineSize(const MyMod& m) -> std::int64_t
{
    auto& sizes = getMods_.mineSizes;
    if (const auto found = sizes.find(m.path); found != sizes.end())
        return found->second;
    auto& files = platform::fileSystem();
    const std::string path = files.dataDirectory() + m.path;
    std::int64_t size = 0;
    if (m.path.back() == '/') {
        for (const auto& e : files.listWithSizes(path))
            size += std::max<std::int64_t>(e.size, 0);
    } else {
        size = std::max<std::int64_t>(files.fileSize(path), 0);
    }
    return sizes[m.path] = size;
}

auto Launcher::getModsCount() const -> int
{
    return getModsCountOf(getMods_.tab);
}

auto Launcher::getModsCountOf(int tab) const -> int
{
    return static_cast<int>(tab == kGetMine     ? getMods_.mine.size()
                            : tab == kGetSearch ? getMods_.shownFound.size()
                            : tab == kGetBest   ? getMods_.best.size()
                                                : 0);
}

// Whether files of the catalogue are those of `where` (a folder's name, or a
// path in WADS/).
static bool isModAt(const std::vector<std::string>& files, const std::string& where)
{
    const std::string& data = platform::fileSystem().dataDirectory();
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
}

auto Launcher::filesOfMod(const std::string& where) const -> std::vector<std::string>
{
    for (const CatalogMaps& m : catalog_.maps)
        if (isModAt(m.files, where))
            return m.files;
    for (const CatalogMod& m : catalog_.mods)
        if (isModAt(m.files, where))
            return m.files;
    for (const CatalogGroup& group : catalog_.groups)
        for (const CatalogEntry& e : group.entries)
            if (e.needs && isModAt(e.files, where))
                return e.files;
    return {};
}

// What a pack of WADS/ needs that is not here ("NEEDS ITS BASE GAME"), or "".
auto Launcher::whatModNeeds(const std::string& where) const -> std::string
{
    for (const CatalogGroup& group : catalog_.groups)
        for (const CatalogEntry& e : group.entries)
            if (e.needs && isModAt(e.files, where))
                return D_DescribeNeeds(e.needs);
    return {};
}

auto Launcher::playMod(const std::string& where) -> const CatalogEntry*
{
    // The game: the one chosen in the list, else the one it was made for,
    // else the first it goes on.
    const auto gameFor = [this](const std::string& home,
                                const std::function<bool(const CatalogEntry&)>& fits) {
        for (const std::string& key : {entry().key, home})
            if (const auto game = plain_.find(key);
                game != plain_.end() && !game->second.named && fits(game->second))
                return key;
        for (const Row& row : allRows_)
            for (const CatalogEntry* e : row.versions)
                if (!e->named && fits(plainOf(e->key)))
                    return e->key;
        return std::string();
    };
    std::string game, title;
    for (const CatalogMaps& m : catalog_.maps)
        if (game.empty() && isModAt(m.files, where)) {
            game = gameFor(m.home, [&m](const CatalogEntry& e) { return D_MapsFit(m, e); });
            title = m.title;
            if (!game.empty())
                modChoices_.setMaps(game, m.key);
        }
    for (const CatalogMod& m : catalog_.mods)
        if (game.empty() && isModAt(m.files, where)) {
            game = gameFor(m.home, [&m](const CatalogEntry& e) { return D_ModFits(m, e); });
            title = m.title;
            if (!game.empty())
                modChoices_.set(game, m.key, true);
        }
    if (game.empty()) {
        std::string why =
            title.empty() ? "THE LAUNCHER DOES NOT KNOW IT" : "YOU HAVE NO GAME FOR IT";
        if (const std::string needs = whatModNeeds(where); !needs.empty())
            why = needs;
        getMods_.stopArmed = false;
        getMods_.note = upperCase(why);
        getMods_.good = false;
        return nullptr;
    }
    modChoices_.save();
    applyChoices(game);
    closeGetMods();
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
    return getMods_.tab == kGetBest     ? getMods_.best
           : getMods_.tab == kGetSearch ? getMods_.shownFound
                                        : kNone;
}

auto Launcher::isHere(const ArchiveMod& m) const -> bool
{
    return getMods_.here.count(upperCase(m.folder())) != 0;
}

auto Launcher::getModsOnline(platform::PadButton cancel) -> bool
{
    platform::NetAddress own;
    if (getMods_.online && platform::network()->localAddress(own))
        return true;
    getMods_.online = bringUpWifi(cancel);
    if (!getMods_.online) {
        getMods_.note = "NO WI-FI CONNECTION";
        getMods_.good = false;
        return false;
    }
    nowOnline();
    return true;
}

// The Wi-Fi is up: what could not be asked for can be now.
auto Launcher::nowOnline() -> void
{
    getMods_.online = true;
    getMods_.detailsFresh.clear();
    for (auto p = getMods_.pictures.begin(); p != getMods_.pictures.end();)
        p = p->second.unreached ? getMods_.pictures.erase(p) : std::next(p);
}

auto Launcher::searchMods(platform::PadButton cancel) -> void
{
    // As it is typed, the checked ones with it in their title or author's
    // name; then the whole archive is asked.
    const int before = getMods_.tab;
    const std::vector<ArchiveMod> had = getMods_.found;
    getMods_.page = false;
    getMods_.tab = kGetSearch;
    getMods_.row[kGetSearch] = 0;
    getMods_.note.clear();
    // (In capitals once: at each letter it would hold the keyboard up.)
    std::vector<std::string> names;
    names.reserve(getMods_.checked.size());
    for (const ArchiveMod& m : getMods_.checked)
        names.push_back(upperCase(m.title + "\n" + m.author));
    const auto matching = [this, &names](const std::string& typed) {
        const std::string wanted = upperCase(typed);
        getMods_.found.clear();
        getMods_.row[kGetSearch] = 0;
        if (wanted.find_first_not_of(' ') == std::string::npos)
            return;
        for (std::size_t i = 0; i < names.size(); ++i)
            if (names[i].find(wanted) != std::string::npos)
                getMods_.found.push_back(getMods_.checked[i]);
        filterMods();
    };
    std::string words;
    getMods_.typing = true;
    const bool typed =
        typeText("SEARCH BY TITLE OR AUTHOR", words, 40, platform::Input::TextKind::Any, matching);
    getMods_.typing = false;
    if (!typed || words.find_first_not_of(' ') == std::string::npos) {
        getMods_.tab = before;
        getMods_.found = had;
        filterMods();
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
    getMods_.wantSearch = words;
}

auto Launcher::isQueued(const ArchiveMod& m) const -> bool
{
    return std::any_of(getMods_.queue.begin(), getMods_.queue.end(),
                       [&m](const ArchiveMod& q) { return q.id == m.id; });
}

auto Launcher::sayGetMods(const std::string& note, bool good) -> void
{
    getMods_.note = note;
    getMods_.good = good;
    sound(good ? "DSITEMUP" : "DSOOF");
    I_Printf("get mods: %s\n", note.c_str());
}

auto Launcher::startMod(const ArchiveMod& mod, platform::PadButton cancel) -> const CatalogEntry*
{
    getMods_.note.clear();
    const bool coming = getMods_.fetching && getMods_.fetching->mod.id == mod.id;
    if (isHere(mod) && !coming && !isQueued(mod)) {
        // (Playing ends what is being fetched: asked once.)
        if (getModsBusy() && !getMods_.stopArmed) {
            getMods_.stopArmed = true;
            return nullptr;
        }
        return playMod(mod.folder());
    }
    if (coming) {
        if (getMods_.stopArmed)
            getMods_.worker.stop(Worker::kMod);
        getMods_.stopArmed = !getMods_.stopArmed;
        return nullptr;
    }
    if (isQueued(mod)) {
        getMods_.queue.erase(std::find_if(getMods_.queue.begin(), getMods_.queue.end(),
                                          [&mod](const ArchiveMod& q) { return q.id == mod.id; }));
        return nullptr;
    }
    getMod(mod, cancel);
    return nullptr;
}

auto Launcher::getMod(const ArchiveMod& mod, platform::PadButton cancel) -> void
{
    if (isQueued(mod) || (getMods_.fetching && getMods_.fetching->mod.id == mod.id) ||
        !getModsOnline(cancel))
        return;
    getMods_.queue.push_back(mod);
    sound("DSPISTOL");
}

auto Launcher::closeGetMods() -> void
{
    closeUpload();
    getMods_.worker.close();
    getMods_.fetching = nullptr;
    getMods_.queue.clear();
    getMods_.wantSearch.clear();
    getMods_.searching = false;
    getMods_.stopArmed = false;
    getMods_.detailsOf = getMods_.detailsAsked = getMods_.detailsLooked = 0;
    getMods_.detailsFresh.clear();
    getMods_.details = {};
    getMods_.lines.clear();
    getMods_.linesOf.clear();
    getMods_.page = false;
    getMods_.pictureComing.clear();
    getMods_.pictures.clear();
    getMods_.pictureOrder.clear();
    getMods_.drawn = {};
    getMods_.drawnKey.clear();
    I_WifiCancel();
    if (getMods_.online)
        platform::network()->disconnect();
    getMods_.online = false;
}

auto Launcher::modDone(const ModTask& task, bool stopped) -> void
{
    getMods_.fetching = nullptr;
    getMods_.stopArmed = false;
    const std::string title = upperCase(task.mod.title);
    if (!task.good) {
        sayGetMods(stopped ? "STOPPED: " + title
                           : task.error + (getMods_.queue.empty() ? "" : ": " + title),
                   false);
        return;
    }
    getMods_.here.insert(upperCase(task.mod.folder()));
    ++getMods_.taken;
    filesChanged_ = true;
    refreshCatalog(); // (in the games' MAPS and MODS from now on)
    listMyMods();
    // (Its picture anew, out of what came.)
    ForgetPicture(std::to_string(task.mod.id));
    getMods_.pictures.erase(pictureKey(task.mod));
    const std::vector<ArchiveMod>& list = getModsList();
    const auto at = static_cast<std::size_t>(getMods_.row[getMods_.tab]);
    const bool chosen = at < list.size() && list[at].id == task.mod.id;
    const std::string needs = whatModNeeds(task.mod.folder());
    const std::string then = " " + (!needs.empty() ? needs
                                    : chosen       ? button(PadGlyph::Start) + " PLAYS IT"
                                                   : "IT IS IN MY MODS");
    // (A long title cut, not what comes after it.)
    const Look& look = lookOf(entry().iwad).ok ? lookOf(entry().iwad) : lookOf(fallback_);
    const int room = V_UiWidth() - 2 * kFooterEdge - textWidth(look, "YOU GOT !" + then);
    sayGetMods("YOU GOT " + fit(look, title, room) + "!" + then, true);
}

auto Launcher::searchDone(const AskTask& task) -> void
{
    getMods_.searching = false;
    if (!task.error.empty()) {
        sayGetMods("THE ARCHIVE: " + task.error, false);
        return;
    }
    getMods_.row[kGetSearch] = 0;
    if (getMods_.tab == kGetSearch)
        getMods_.page = false;
    // Those with it in their title, then those by such an author.
    const bool read = ReadSearch(task.answers[0], getMods_.checked, getMods_.found);
    std::vector<ArchiveMod> more;
    if (ReadSearch(task.answers[1], getMods_.checked, more))
        for (ArchiveMod& m : more)
            if (std::none_of(getMods_.found.begin(), getMods_.found.end(),
                             [&m](const ArchiveMod& f) { return f.id == m.id; }))
                getMods_.found.push_back(std::move(m));
    filterMods();
    const auto count = static_cast<int>(getMods_.found.size());
    const std::string words = upperCase(getMods_.words);
    getMods_.good = read && count > 0;
    getMods_.note = !read        ? "THE ARCHIVE'S ANSWER COULD NOT BE READ"
                    : count == 0 ? "NOTHING FOUND FOR " + words
                                 : std::to_string(count) + " FOUND FOR " + words;
    I_Printf("get mods: %d found\n", count);
}

auto Launcher::detailsDone(const AskTask& task) -> void
{
    GetMods& g = getMods_;
    const int id = g.detailsAsked;
    g.detailsFresh.insert(id);
    ModDetails now;
    std::string error = task.error;
    if (error.empty() && !ReadDetails(task.answers[0], now))
        error = "ITS ANSWER COULD NOT BE READ";
    I_Printf("get mods: %d reviews, %d paragraphs %s\n", static_cast<int>(now.reviews.size()),
             static_cast<int>(now.readme.size()), error.c_str());
    if (g.detailsOf == id && g.detailsError.empty()) {
        // (The kept ones are shown: changed only if these are others.)
        if (!error.empty() || PackDetails(now) == PackDetails(g.details))
            return;
    }
    g.detailsOf = id;
    g.details = std::move(now);
    g.detailsError = error;
    g.linesOf.clear();
    if (error.empty())
        KeepDetails(id, g.details);
}

auto Launcher::hasDetails(const ArchiveMod& m) -> bool
{
    GetMods& g = getMods_;
    if (g.detailsOf == m.id)
        return true;
    if (g.detailsLooked == m.id)
        return false;
    g.detailsLooked = m.id;
    ModDetails kept;
    if (!ReadKeptDetails(m.id, kept))
        return false;
    g.detailsOf = m.id;
    g.details = std::move(kept);
    g.detailsError.clear();
    g.linesOf.clear();
    return true;
}

// The chosen one's details, once its page is open for a moment: those kept
// at once, and what the archive has now (its picture goes first, unless they
// are waited for).
auto Launcher::askDetails() -> void
{
    GetMods& g = getMods_;
    const std::vector<ArchiveMod>& list = getModsList();
    if (!g.page || list.empty())
        return;
    const ArchiveMod& m = list[static_cast<std::size_t>(g.row[g.tab])];
    if (g.pageTab == kPageInfo && nowMs() - g.moved < 300)
        return;
    hasDetails(m);
    if (!g.online || g.searching || g.detailsAsked == m.id || g.detailsFresh.count(m.id))
        return;
    if (g.pageTab == kPageInfo && m.picture.bytes > 0 && !g.pictures.count(pictureKey(m)))
        return;
    if (g.worker.isFree(Worker::kQuick)) {
        g.detailsAsked = m.id;
        g.worker.start(Worker::kQuick,
                       std::make_unique<AskTask>(std::vector<std::string>{DetailsTarget(m.id)}));
    } else if (g.detailsAsked || g.pageTab != kPageInfo) {
        g.worker.stop(Worker::kQuick);
    }
}

// Each turn: what the worker has done taken, and the next thing given to it.
auto Launcher::pollGetMods() -> void
{
    GetMods& g = getMods_;
    g.worker.poll();
    bool stopped = false;
    if (const auto task = g.worker.over(Worker::kMod, stopped))
        modDone(static_cast<const ModTask&>(*task), stopped);
    if (g.worker.isFree(Worker::kMod) && !g.queue.empty()) {
        auto task = std::make_unique<ModTask>(g.queue.front());
        g.queue.pop_front();
        g.fetching = task.get();
        g.worker.start(Worker::kMod, std::move(task));
    }
    if (const auto task = g.worker.over(Worker::kQuick, stopped)) {
        if (g.searching) {
            if (stopped)
                g.searching = false;
            else
                searchDone(static_cast<const AskTask&>(*task));
        } else if (g.detailsAsked) {
            if (!stopped)
                detailsDone(static_cast<const AskTask&>(*task));
            g.detailsAsked = 0;
        } else if (!stopped) {
            auto& done = static_cast<PictureTask&>(*task);
            keepInMind(done.key, std::move(done.picture), done.unreached);
        }
        g.pictureComing.clear();
    }
    if (!g.wantSearch.empty()) {
        if (g.worker.isFree(Worker::kQuick)) {
            I_Printf("get mods: searching for %s\n", g.wantSearch.c_str());
            g.worker.start(Worker::kQuick, std::make_unique<AskTask>(std::vector<std::string>{
                                               SearchTarget(g.wantSearch, "title"),
                                               SearchTarget(g.wantSearch, "author")}));
            g.searching = true;
            g.wantSearch.clear();
        } else {
            g.worker.stop(Worker::kQuick);
        }
    }
    if (g.fetching || g.searching)
        platform::system().noteActivity();
}

// --- Pictures -----------------------------------------------------------------

auto Launcher::keepInMind(const std::string& key, ModPicture picture, bool unreached) -> void
{
    constexpr std::size_t kMost = 24; // (32 KB each)
    GetMods& g = getMods_;
    if (g.pictures.count(key) == 0)
        g.pictureOrder.push_back(key);
    g.pictures[key] = {std::move(picture), unreached};
    g.drawnKey.clear();
    while (g.pictureOrder.size() > kMost) {
        g.pictures.erase(g.pictureOrder.front());
        g.pictureOrder.pop_front();
    }
}

// The colours of a picture without its own: the game's.
auto Launcher::gamePalette() -> const std::vector<std::uint8_t>&
{
    const Look& look = lookOf(entry().iwad);
    return (look.ok ? look : lookOf(fallback_)).playpal;
}

// Asked for, unless it is known already (or can have none).
auto Launcher::askPicture(const ArchiveMod& m) -> bool
{
    const std::string key = pictureKey(m);
    const bool here = isHere(m);
    if (getMods_.pictures.count(key) || (m.picture.bytes == 0 && !here))
        return false;
    getMods_.pictureComing = key;
    getMods_.worker.start(
        Worker::kQuick,
        std::make_unique<PictureTask>(key, std::to_string(m.id),
                                      here ? filesOfMod(m.folder()) : std::vector<std::string>(), m,
                                      getMods_.online, gamePalette()));
    return true;
}

auto Launcher::staysOn(const std::string& key) -> bool
{
    if (getMods_.wantedKey != key) {
        getMods_.wantedKey = key;
        getMods_.moved = nowMs();
    }
    return nowMs() - getMods_.moved > 200;
}

auto Launcher::wantLocalPicture(const std::string& key, const std::vector<std::string>& files)
    -> void
{
    GetMods& g = getMods_;
    if (!staysOn(key) || g.pictures.count(key))
        return;
    if (g.worker.isFree(Worker::kQuick)) {
        g.pictureComing = key;
        g.worker.start(Worker::kQuick, std::make_unique<PictureTask>(key, "", files, ArchiveMod{},
                                                                     false, gamePalette()));
    } else if (!g.searching && !g.detailsAsked && g.pictureComing != key) {
        g.worker.stop(Worker::kQuick);
    }
}

auto Launcher::wantPicture() -> void
{
    GetMods& g = getMods_;
    const int at = g.row[g.tab];
    if (at < 0 || at >= getModsCount())
        return;
    if (g.tab == kGetMine) {
        const MyMod& m = g.mine[static_cast<std::size_t>(at)];
        wantLocalPicture(pictureKey(m), filesOfMod(m.path));
        return;
    }
    const std::vector<ArchiveMod>& list = getModsList();
    const ArchiveMod& chosen = list[static_cast<std::size_t>(at)];
    if (!staysOn(pictureKey(chosen)))
        return;
    if (!g.worker.isFree(Worker::kQuick)) {
        // (Another one's is on its way: this one's first.)
        if (!g.searching && !g.detailsAsked && g.pictureComing != pictureKey(chosen) &&
            !g.pictures.count(pictureKey(chosen)) && (chosen.picture.bytes || isHere(chosen)))
            g.worker.stop(Worker::kQuick);
        return;
    }
    if (askPicture(chosen))
        return;
    // Its neighbours', for when they are looked at (not while a mod is
    // fetched: that goes first).
    if (!g.online || getModsBusy())
        return;
    for (const int step : {1, 2, 3, -1, 4, 5, -2, 6, 7, 8})
        if (at + step >= 0 && at + step < static_cast<int>(list.size()) &&
            askPicture(list[static_cast<std::size_t>(at + step)]))
            return;
}

auto Launcher::drawPicture(const Look& look, const std::string& key, bool possible, int x, int y,
                           int width) -> void
{
    GetMods& g = getMods_;
    const int height = width * ModPicture::kHeight / ModPicture::kWidth;
    const auto found = g.pictures.find(key);
    const bool known = found != g.pictures.end();
    const auto frame = static_cast<std::uint8_t>(nearest(look.playpal, 90, 75, 65));
    for (int row = -1; row <= height; ++row)
        for (int col = -1; col <= width; ++col)
            V_UiPut(x + col, y + row,
                    row < 0 || col < 0 || row == height || col == width ? frame : 0);
    if (!known || found->second.picture.empty()) {
        const bool connecting = platform::network() && platform::network()->connecting() ==
                                                           platform::Network::Connecting::Yes;
        const bool unreached = known && found->second.unreached;
        const std::string says =
            (!known && possible) || (unreached && connecting)
                ? std::string(static_cast<std::size_t>(nowMs() / 400 % 3) + 1, '.')
            : unreached ? (g.online ? "NOT REACHED" : "NO WI-FI")
                        : "NO PICTURE";
        drawText(look, x + (width - (says[0] == '.' ? 12 : textWidth(look, says))) / 2,
                 y + height / 2 - 4, says, look.grey);
        return;
    }
    if (g.drawnKey != key || g.drawnFor != &look || g.drawnWidth != width) {
        // Nine looks at it for each pixel; in the palette shown, each colour
        // looked for once.
        const std::vector<std::uint16_t>& from = found->second.picture.pixels;
        std::vector<std::int16_t> nearestTo(65536, -1);
        g.drawn.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        for (int i = 0; i < width * height; ++i) {
            int red = 0, green = 0, blue = 0;
            for (int k = 0; k < 9; ++k) {
                const int sx = (i % width * 3 + k % 3) * ModPicture::kWidth / (width * 3);
                const int sy = (i / width * 3 + k / 3) * ModPicture::kHeight / (height * 3);
                const int c = from[static_cast<std::size_t>(sy * ModPicture::kWidth + sx)];
                red += c & 31;
                green += c >> 5 & 63;
                blue += c >> 11;
            }
            red = red * 255 / (31 * 9);
            green = green * 255 / (63 * 9);
            blue = blue * 255 / (31 * 9);
            std::int16_t& is =
                nearestTo[static_cast<std::size_t>(red >> 3 | green >> 2 << 5 | blue >> 3 << 11)];
            if (is < 0)
                is = static_cast<std::int16_t>(nearest(look.playpal, red, green, blue));
            g.drawn[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(is);
        }
        g.drawnKey = key;
        g.drawnFor = &look;
        g.drawnWidth = width;
    }
    for (int row = 0; row < height; ++row)
        for (int col = 0; col < width; ++col)
            V_UiPut(x + col, y + row, g.drawn[static_cast<std::size_t>(row * width + col)]);
}

auto Launcher::drawNames(const Look& look, int count, int at,
                         const std::function<NameRow(int)>& row, int listTop) -> void
{
    const int left = 12 + pictureWidth() + 8, right = V_UiWidth() - 12;
    const int rows = (footerTop() - listTop) / kRowHeight;
    const int top = std::clamp(at - rows + 3, 0, std::max(0, count - rows));
    for (int i = top; i < count && i < top + rows; ++i) {
        const NameRow r = row(i);
        const int y = listTop + (i - top) * kRowHeight;
        if (i == at)
            drawText(look, left, y, ">", look.white);
        const int valueX = right - textWidth(look, r.value);
        drawText(look, valueX, y, r.value, r.valueColour);
        // (Its tag: in the same place on every row, so they line up.)
        const int tagX =
            r.tag.empty() ? valueX : right - textWidth(look, "OFF") - 8 - textWidth(look, r.tag);
        if (!r.tag.empty())
            drawText(look, tagX, y, r.tag, look.grey);
        const int textEnd = r.tag.empty() ? valueX - (r.value.empty() ? 0 : 6) : tagX - 6;
        drawText(look, left + 10, y, fit(look, r.title, textEnd - left - 10),
                 r.greyed  ? look.grey
                 : i == at ? look.white
                           : r.colour);
    }
}

auto Launcher::drawStars(const Look& look, int x, int y, double rating) -> int
{
    // The star's pictures in the sprite sheet (art/ui.png), lit and not.
    namespace stars = engine::art::sprites::stars;
    constexpr int kStep = 8;
    if (look.playpal.size() < 768)
        return 5 * kStep;
    const int wide = stars::lit.width;
    for (int star = 0; star < 5; ++star) {
        // (Part of one: from its left.)
        const int upTo = static_cast<int>(std::lround((rating - star) * wide));
        const int sx = x + star * kStep;
        engine::art::drawUi(sx, y, stars::unlit, look.playpal.data());
        if (upTo > 0)
            engine::art::drawUi(sx, y, stars::lit, look.playpal.data(), nullptr, upTo);
    }
    return 5 * kStep;
}

auto Launcher::drawChosen(const Look& look, const std::string& key, bool possible,
                          const std::string& title, const std::vector<Detail>& details, int top)
    -> void
{
    constexpr int kLeft = 12;
    const int width = pictureWidth();
    int y = top + 1;
    // (key "": none, as a label has; its details at the top.)
    if (!key.empty()) {
        drawPicture(look, key, possible, kLeft, y, width);
        y += width * ModPicture::kHeight / ModPicture::kWidth + 4;
    }
    const auto line = [&](const Detail& d) {
        if (y + kRowHeight > footerTop() - 3) // (a download's bar)
            return;
        int x = kLeft;
        if (d.stars >= 0)
            x += drawStars(look, x, y, d.stars) + 4;
        drawText(look, x, y, d.label, look.grey);
        x += textWidth(look, d.label);
        drawText(look, x, y, fit(look, d.text, kLeft + width + 4 - x), d.colour);
        y += kRowHeight;
    };
    // (Its whole name: in the list it may be cut. As many lines as there is
    // room for over the details.)
    const std::size_t most = details.size() < 4 ? 3 : 2;
    std::vector<std::string> name = wrapped(look, title, width + 4);
    for (std::size_t i = most; i < name.size(); ++i)
        name[most - 1] += " " + name[i];
    name.resize(std::min(name.size(), most));
    for (const std::string& part : name)
        line({part, look.gold});
    for (const Detail& d : details)
        if (!d.text.empty())
            line(d);
}

auto Launcher::wrapped(const Look& look, const std::string& text, int width, int firstLines,
                       int firstWidth) -> std::vector<std::string>
{
    std::vector<std::string> lines;
    std::string line;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        const std::string word = text.substr(at, end - at);
        at = end + 1;
        const std::string longer = line.empty() ? word : line + " " + word;
        const int room = static_cast<int>(lines.size()) < firstLines ? firstWidth : width;
        if (line.empty() || textWidth(look, longer) <= room) {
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

auto Launcher::drawPageTabs(const Look& look, const std::string& title) -> void
{
    if (getMods_.tab == kGetMine)
        drawTabBar(look, {"INFO", "README"}, getMods_.pageTab == kPageInfo ? 0 : 1);
    else
        drawTabBar(look, {"INFO", "REVIEWS", "README"}, getMods_.pageTab);
    // Its title under the tabs' line, what the page shows under it (as a
    // game's details).
    const std::string shown = fit(look, title, V_UiWidth() - 24);
    drawText(look, (V_UiWidth() - textWidth(look, shown)) / 2, listTop(), shown, look.white);
}

// MY MODS' page: what is known of it here.
auto Launcher::drawMyPage(const Look& look, const MyMod& m) -> void
{
    drawPageTabs(look, m.title);
    if (getMods_.pageTab != kPageInfo) {
        drawLines(look);
        return;
    }
    constexpr int kLeft = 12, kValue = 50;
    const int picture = pictureWidth();
    drawPicture(look, pictureKey(m), true, kLeft, titledTop() + 1, picture);
    const int beside = kLeft + picture + 8;
    int y = titledTop();
    const auto row = [&](const char* name, const std::string& value) {
        drawText(look, beside, y, name, look.grey);
        for (const std::string& line :
             wrapped(look, value, V_UiWidth() - kLeft - beside - kValue)) {
            drawText(look, beside + kValue, y, line, look.white);
            y += kRowHeight;
        }
    };
    row("IS", m.kind == "MOD" ? "A GAMEPLAY MOD" : "A LEVEL PACK");
    if (m.kind != "MOD")
        row("HAS", m.kind);
    row("SIZE", megabytes(mineSize(m)));
    row("IN", "WADS/" + upperCase(m.path));
    row("ON FOR", m.on.empty() ? "NO GAME" : m.on);
}

// The game a mod is for: as it was checked, else by its folder in the
// archive ("" where that does not tell).
static std::string madeFor(const ArchiveMod& m)
{
    const bool two = m.checked ? m.game == "doom2" : m.file.compare(0, 13, "levels/doom2/") == 0;
    const bool one = m.checked ? m.game == "doom" : m.file.compare(0, 12, "levels/doom/") == 0;
    return two ? "DOOM II" : one ? "DOOM" : "";
}

auto Launcher::drawGetPage(const Look& look, const ArchiveMod& m) -> void
{
    constexpr int kLeft = 12, kValue = 50;
    drawPageTabs(look, upperCase(m.title));
    if (getMods_.pageTab != kPageInfo) {
        drawLines(look);
        return;
    }
    int y = titledTop();
    // Its picture at the left and its details beside it; a line under both,
    // then what it is, across the page. (The picture a little smaller than
    // in the list: room for the words.)
    const int picture = std::min(pictureWidth(), 128);
    const int pictureTop = y + 1;
    const std::string key = pictureKey(m);
    const bool possible = m.picture.bytes > 0 || isHere(m);
    drawPicture(look, key, possible, kLeft, pictureTop, picture);
    const int beside = kLeft + picture + 8;
    const int room = V_UiWidth() - kLeft - beside;
    const auto row = [&](const char* name, const std::string& value, const std::uint8_t* colour) {
        drawText(look, beside, y, name, look.grey);
        drawText(look, beside + kValue, y, fit(look, value, room - kValue), colour);
        y += kRowHeight;
    };
    char rating[32] = "NONE YET";
    if (m.votes > 0) {
        std::snprintf(rating, sizeof(rating), "%.1f (%d)", m.rating, m.votes);
        drawStars(look, beside + kValue, y + 2 * kRowHeight, m.rating);
    }
    row("BY", m.author.empty() ? "?" : upperCase(m.author), look.white);
    row("YEAR", m.year ? std::to_string(m.year) : "?", look.white);
    drawText(look, beside, y, "RATING", look.grey);
    drawText(look, beside + kValue + (m.votes > 0 ? 44 : 0), y, rating, look.white);
    y += kRowHeight;
    row("SIZE", megabytes(m.size), look.white);
    if (const std::string game = madeFor(m); !game.empty())
        row("FOR",
            game + (!m.checked
                        ? ""
                        : ", " + std::to_string(m.maps) + (m.maps == 1 ? " LEVEL" : " LEVELS")),
            look.white);
    if (m.checked) {
        row("PSP", "CHECKED: IT LOADS", look.gold);
    } else {
        row("PSP", "NOT TESTED", nullptr);
    }
    const int pictureEnd = pictureTop + picture * ModPicture::kHeight / ModPicture::kWidth + 1;
    y = std::max(y, pictureEnd) + 4;
    const auto rule = static_cast<std::uint8_t>(nearest(look.playpal, 90, 75, 65));
    for (int x = kLeft; x < V_UiWidth() - kLeft; ++x)
        V_UiPut(x, y, rule);
    y += 5;
    // (What does not fit is on README: the author's whole text.)
    const int bottom = footerTop() - 3; // (a download's bar)
    std::vector<std::string> lines = wrapped(look, upperCase(m.about), V_UiWidth() - 2 * kLeft);
    const auto fits = static_cast<std::size_t>(std::max(0, (bottom - y) / kRowHeight));
    if (lines.size() > fits && fits > 0) {
        lines.resize(fits);
        lines.back() = fit(look, lines.back() + " ...", V_UiWidth() - 2 * kLeft);
    }
    for (const std::string& line : lines) {
        drawText(look, kLeft, y, line, look.grey);
        y += kRowHeight;
    }
}

// The text file that came with a mod here (the longest, if there are more).
auto Launcher::readmeHere(const std::string& where) const -> std::vector<std::string>
{
    auto& files = platform::fileSystem();
    const std::vector<std::string> wads = filesOfMod(where);
    const std::string folder =
        wads.empty() ? "" : wads.front().substr(0, wads.front().rfind('/') + 1);
    if (folder.size() <= files.dataDirectory().size()) // (a WAD alone in WADS/)
        return {};
    std::string best;
    std::int64_t size = 0;
    for (const auto& e : files.listWithSizes(folder))
        if (e.name.size() > 4 && strcasecmp(e.name.c_str() + e.name.size() - 4, ".txt") == 0 &&
            strcasecmp(e.name.c_str(), "doompsp.txt") != 0 && e.size > size) {
            best = e.name;
            size = e.size;
        }
    auto file = best.empty() ? nullptr : files.open(folder + best, platform::File::Mode::Read);
    std::string text(static_cast<std::size_t>(std::min<std::int64_t>(size, 32 * 1024)), '\0');
    if (!file || !file->readExact(text.data(), text.size()))
        return {};
    return Paragraphs(text);
}

// The tab's lines, for the width there is; once (thousands of words).
auto Launcher::makeLines(const Look& look) -> void
{
    GetMods& g = getMods_;
    const auto at = static_cast<std::size_t>(g.row[g.tab]);
    const bool mine = g.tab == kGetMine;
    const int id = mine ? 0 : getModsList()[at].id;
    const bool answered = !mine && g.detailsOf == id;
    const std::string of = (mine ? pictureKey(g.mine[at]) : std::to_string(id)) + "/" +
                           std::to_string(g.pageTab) +
                           (answered          ? "+"
                            : getMods_.online ? "-"
                                              : "0");
    if (g.linesOf == of)
        return;
    g.linesOf = of;
    g.linesTop = 0;
    g.lines.clear();
    const int width = V_UiWidth() - 2 * 12 - 4;
    const auto add = [&](const std::string& text) {
        for (std::string& line : wrapped(look, upperCase(text), width))
            g.lines.push_back({std::move(line), 0, false});
    };
    if (g.pageTab == kPageReviews && answered) {
        for (const Review& r : g.details.reviews) {
            g.lines.push_back({r.name.empty() ? "SOMEBODY" : upperCase(r.name), r.vote, true});
            add(r.text);
            g.lines.emplace_back();
        }
    } else if (g.pageTab == kPageReadme) {
        // (The archive's; else the one that came with it.)
        std::vector<std::string> readme;
        if (answered)
            readme = g.details.readme;
        if (readme.empty() && (mine || isHere(getModsList()[at])))
            readme = readmeHere(mine ? g.mine[at].path : getModsList()[at].folder());
        for (const std::string& paragraph : readme) {
            if (paragraph.empty())
                g.lines.emplace_back();
            else
                add(paragraph);
        }
    }
    if (g.lines.empty())
        add(!mine && !answered                 ? (g.online ? "ASKING THE ARCHIVE..." : "NO WI-FI")
            : !mine && !g.detailsError.empty() ? "THE ARCHIVE: " + g.detailsError
            : g.pageTab == kPageReviews        ? "NOBODY HAS WRITTEN ONE YET"
                                               : "IT CAME WITHOUT ONE");
}

auto Launcher::drawLines(const Look& look) -> void
{
    constexpr int kLeft = 12;
    makeLines(look);
    const GetMods& g = getMods_;
    const int count = static_cast<int>(g.lines.size());
    for (int i = g.linesTop; i < count && i < g.linesTop + titledRows(); ++i) {
        const PageLine& line = g.lines[static_cast<std::size_t>(i)];
        const int y = titledTop() + (i - g.linesTop) * kRowHeight;
        const int after = line.stars ? drawStars(look, kLeft, y, line.stars) + 6 : 0;
        drawText(look, kLeft + after, y, line.text, line.heading ? look.gold : look.grey);
    }
    // How far down this is.
    if (count <= titledRows())
        return;
    const int height = titledRows() * kRowHeight;
    const int size = std::max(6, height * titledRows() / count);
    const int from = (height - size) * g.linesTop / (count - titledRows());
    const auto bar = static_cast<std::uint8_t>(nearest(look.playpal, 150, 150, 150));
    for (int y = from; y < from + size && y < height; ++y)
        for (int x = V_UiWidth() - 6; x < V_UiWidth() - 4; ++x)
            V_UiPut(x, titledTop() + y, bar);
}

auto Launcher::handleLines(const Input& in) -> void
{
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    getMods_.linesTop =
        std::clamp(getMods_.linesTop + in.upDown * 2 + turn * (titledRows() - 1), 0,
                   std::max(0, static_cast<int>(getMods_.lines.size()) - titledRows()));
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
        if (!getMods_.page) { // (MY MODS' page)
            drawTabBar(look, {"BEST", "SEARCH", "MY MODS", "ADD MODS"}, getMods_.tab);
        }
        if (getMods_.tab == kGetAdd) {
            drawAddMods(look);
            return;
        }
        if (getMods_.tab == kGetMine) {
            drawMyMods(look);
            return;
        }
        if (list.empty() && getMods_.tab == kGetBest) {
            drawText(look, 28, listTop() + kRowHeight * 2, "NONE SHOWN", look.gold);
            drawText(look, 28, listTop() + kRowHeight * 4,
                     std::to_string(getMods_.checked.size()) + " HIDDEN BY THE FILTER", look.grey);
        } else if (list.empty() && !getMods_.searching && getMods_.wantSearch.empty()) {
            drawText(look, 28, listTop() + kRowHeight, "THE WHOLE IDGAMES ARCHIVE,", nullptr);
            drawText(look, 28, listTop() + kRowHeight * 2, "BY TITLE OR AUTHOR", nullptr);
            drawText(look, 28, listTop() + kRowHeight * 4,
                     getMods_.typing ? button(PadGlyph::Start) + " ASKS IT FOR WHAT YOU TYPE"
                                     : button(PadGlyph::Square) + " TYPES WHAT TO LOOK FOR",
                     look.grey);
        }
        drawNames(look, static_cast<int>(list.size()), at, [&](int i) {
            const ArchiveMod& m = list[static_cast<std::size_t>(i)];
            NameRow r;
            r.title = upperCase(m.title);
            r.value = getMods_.fetching && getMods_.fetching->mod.id == m.id
                          ? std::to_string(getMods_.fetching->percent) + "%"
                      : isQueued(m) ? "NEXT"
                                    : "";
            r.valueColour = look.gold;
            r.colour = isHere(m) ? look.gold : nullptr;
            return r;
        });
        if (chosen) {
            const ArchiveMod& m = *chosen;
            char rating[24] = "NOT RATED YET";
            if (m.votes > 0)
                std::snprintf(rating, sizeof(rating), "%.1f", m.rating);
            // (What it takes to choose; all else is on its page.)
            drawChosen(look, pictureKey(m), m.picture.bytes > 0 || isHere(m), "",
                       {{rating, look.white, m.votes > 0 ? m.rating : -1},
                        {m.author.empty() ? "?" : upperCase(m.author), look.white, -1, "BY: "},
                        {m.year ? std::to_string(m.year) : "?", look.white, -1, "YEAR: "},
                        {megabytes(m.size), look.white, -1, "SIZE: "},
                        {madeFor(m), look.white, -1, "FOR: "},
                        {m.checked ? std::to_string(m.maps) + (m.maps == 1 ? " MAP" : " MAPS")
                                   : "NOT TESTED",
                         look.grey}});
        }
    }
    const bool coming = chosen && getMods_.fetching && getMods_.fetching->mod.id == chosen->id;
    Footer footer;
    if (getMods_.page && getMods_.pageTab == kPageReviews && chosen &&
        getMods_.detailsOf == chosen->id && !getMods_.details.reviews.empty())
        footer.note =
            std::to_string(getMods_.details.reviews.size()) + " REVIEWS, THE NEWEST FIRST";
    else if (getMods_.page && getMods_.pageTab == kPageInfo && chosen && isHere(*chosen))
        footer.note = "YOU HAVE IT";
    else if (const ModFilter f = modFilter();
             !getMods_.page && getMods_.tab == kGetBest && !f.all()) {
        // (What is shown, and of how many.)
        footer.note = std::to_string(getMods_.best.size()) + " OF " +
                      std::to_string(getMods_.checked.size()) + ":";
        const auto add = [&footer](const std::string& what) {
            footer.note += (footer.note.back() == ':' ? " " : ", ") + what;
        };
        if (f.type)
            add(ModFilter::kTypes[f.type]);
        if (f.game)
            add(ModFilter::kGames[f.game]);
        if (f.length)
            add(ModFilter::kLengths[f.length]);
        if (f.years)
            add(ModFilter::kYears[f.years]);
        if (f.show)
            add(ModFilter::kShows[f.show]);
        if (f.sort)
            add(ModFilter::kSorts[f.sort]);
    }
    const char* const start = !chosen                       ? ""
                              : coming || isQueued(*chosen) ? "STOP"
                              : isHere(*chosen)             ? "PLAY"
                                                            : "GET IT";
    footer.hints = {{V_ConfirmButton(), getMods_.page ? "" : "INFO", "", !chosen},
                    {PadGlyph::Square,
                     !getMods_.page ? (getMods_.tab == kGetBest ? "FILTER" : "SEARCH")
                     : chosen && isHere(*chosen) && !coming && !isQueued(*chosen) ? "GET AGAIN"
                                                                                  : ""},
                    {V_BackButton(), "BACK"},
                    {PadGlyph::Start, start}};
    footer.noteRight = {PadGlyph::Select, getMods_.page ? "" : "FILTER"};
    getModsNote(look, footer);
    if (drawModFilter(look))
        return;
    drawFooter(look, footer);
}

// The note line: what wants an answer, what came of the last thing done,
// what goes on (with how far a mod is, over the line), or what it has.
auto Launcher::getModsNote(const Look& look, Footer& footer) -> void
{
    const GetMods& g = getMods_;
    if (g.fetching) {
        const int percent = g.fetching->percent;
        const int lit = nearest(look.playpal, 240, 184, 64);
        const int unlit = nearest(look.playpal, 60, 50, 45);
        const int full = (V_UiWidth() - 2 * kFooterEdge) * percent / 100;
        for (int y = footerTop() - 4; y < footerTop() - 1; ++y)
            for (int x = 0; x < V_UiWidth() - 2 * kFooterEdge; ++x)
                V_UiPut(kFooterEdge + x, y, static_cast<std::uint8_t>(x < full ? lit : unlit));
    }
    if (!status_.empty()) {
        footer.note = status_;
    } else if (g.stopArmed) {
        const int at = g.row[g.tab];
        const std::vector<ArchiveMod>& list = getModsList();
        const bool coming = g.fetching && at < static_cast<int>(list.size()) &&
                            list[static_cast<std::size_t>(at)].id == g.fetching->mod.id;
        footer.note = g.leaveArmed ? button(V_BackButton()) + " AGAIN STOPS THE DOWNLOAD AND LEAVES"
                      : coming ? button(PadGlyph::Start) + " AGAIN STOPS IT"
                               : button(PadGlyph::Start) + " AGAIN STOPS THE DOWNLOAD AND PLAYS";
        footer.tone = Tone::Warn;
    } else if (!g.note.empty()) {
        footer.note = g.note;
        footer.tone = g.good ? Tone::Gold : Tone::Warn;
    } else if (g.searching || !g.wantSearch.empty()) {
        footer.note = "ASKING THE ARCHIVE...";
        footer.tone = Tone::Gold;
    } else if (g.fetching) {
        const ModTask& t = *g.fetching;
        const int stage = t.stage;
        const std::string title = fit(look, upperCase(t.mod.title), V_UiWidth() / 3);
        footer.note =
            title + ": " +
            (stage == ModTask::Connecting  ? "CONNECTING..."
             : stage == ModTask::Fetching  ? megabytes(t.got) + " OF " + megabytes(t.whole)
             : stage == ModTask::Unpacking ? "UNPACKING " + std::to_string(t.percent) + "%"
                                           : "LOOKING AT IT...");
        if (!g.queue.empty())
            footer.note += ", " + std::to_string(g.queue.size()) + " MORE";
        footer.tone = Tone::Gold;
    }
}

auto Launcher::drawMyMods(const Look& look) -> void
{
    const std::vector<MyMod>& mine = getMods_.mine;
    const int at = getMods_.row[kGetMine];
    if (mine.empty()) {
        drawText(look, 28, listTop() + kRowHeight * 2, "NO LEVEL PACKS OR MODS YET", look.grey);
        drawText(look, 28, listTop() + kRowHeight * 4, "BEST AND SEARCH HAVE SOME", nullptr);
    }
    if (getMods_.page && !mine.empty())
        drawMyPage(look, mine[static_cast<std::size_t>(at)]);
    else
        drawNames(look, static_cast<int>(mine.size()), at, [&mine](int i) {
            NameRow r;
            r.title = mine[static_cast<std::size_t>(i)].title;
            return r;
        });
    if (!mine.empty() && !getMods_.page) {
        const MyMod& m = mine[static_cast<std::size_t>(at)];
        drawChosen(look, pictureKey(m), true, "",
                   {{m.kind == "MOD" ? "GAMEPLAY MOD" : m.kind, look.white},
                    {megabytes(mineSize(m)), look.white, -1, "SIZE: "},
                    {m.on.empty() ? "NO GAME" : m.on, look.white, -1, "ON: "}});
    }
    const bool armed = getMods_.armed == at && !mine.empty();
    const MyMod* chosen = mine.empty() ? nullptr : &mine[static_cast<std::size_t>(at)];
    Footer footer;
    footer.note = armed ? button(PadGlyph::Square) + " AGAIN DELETES " + chosen->title
                  : !getMods_.note.empty()         ? getMods_.note
                  : !chosen                        ? ""
                  : chosen->kind == "NEEDS A GAME" ? "THE GAME IT IS FOR IS NOT HERE"
                                                   : "";
    footer.tone = armed                   ? Tone::Warn
                  : getMods_.note.empty() ? Tone::Grey
                  : getMods_.good         ? Tone::Gold
                                          : Tone::Warn;
    footer.hints = {{V_ConfirmButton(), getMods_.page ? "" : "INFO", "", !chosen},
                    {PadGlyph::Square, "DELETE", "", !chosen},
                    {V_BackButton(), "BACK"},
                    {PadGlyph::Start, chosen ? "PLAY" : ""}};
    footer.noteRight = {PadGlyph::Select, getMods_.page ? "" : "FILTER"};
    if (!armed && (getModsBusy() || getMods_.searching))
        getModsNote(look, footer);
    if (drawModFilter(look))
        return;
    drawFooter(look, footer);
}

auto Launcher::drawModFilter(const Look& look) -> bool
{
    const GetMods& g = getMods_;
    if (!g.filtering)
        return false;
    const std::size_t of = g.tab == kGetBest     ? g.checked.size()
                           : g.tab == kGetSearch ? g.found.size()
                                                 : g.mineAll.size();
    drawFilterPanel(look, filterRows(), g.filterRow,
                    std::to_string(getModsCount()) + " OF " + std::to_string(of) + " SHOWN");
    return true;
}

// MY MODS' buttons: Start plays the one chosen; Square, and Square again,
// deletes it.
auto Launcher::handleMyMods(const Input& in) -> const CatalogEntry*
{
    if (getMods_.mine.empty())
        return nullptr;
    const int at =
        std::clamp(getMods_.row[kGetMine], 0, static_cast<int>(getMods_.mine.size()) - 1);
    if (in.down(platform::PadButton::Start)) {
        if (getModsBusy() && !getMods_.stopArmed) {
            getMods_.stopArmed = true;
            return nullptr;
        }
        return playMod(getMods_.mine[static_cast<std::size_t>(at)].path);
    }
    if (in.down(in.confirm) && !getMods_.page) {
        getMods_.page = true;
        getMods_.pageTab = kPageInfo;
    }
    if (!in.down(platform::PadButton::West))
        return nullptr;
    getMods_.note.clear();
    if (getMods_.armed != at) {
        getMods_.armed = at;
        return nullptr;
    }
    getMods_.armed = -1;
    getMods_.page = false;
    deleteMyMod(getMods_.mine[static_cast<std::size_t>(at)]);
    sound("DSBAREXP");
    return nullptr;
}

// Screen::GetMods's buttons, and the worker's turn.
auto Launcher::handleGetMods(const Input& in) -> const CatalogEntry*
{
    GetMods& g = getMods_;
    if (!g.online && platform::network() &&
        platform::network()->connecting() == platform::Network::Connecting::Up)
        nowOnline();
    pollGetMods();
    if (g.wantSearch.empty()) {
        askDetails();
        wantPicture();
    }
    if (g.filtering) {
        handleModFilter(in);
        return nullptr;
    }
    if (g.tab == kGetAdd && handleAddMods(in))
        return nullptr;
    const std::vector<ArchiveMod>& list = getModsList();
    const int count = getModsCount();
    int& at = g.row[g.tab];
    at = std::clamp(at, 0, std::max(0, count - 1));
    const int before = at, tabBefore = g.tab;
    // Up and down, or a page at a time (the list is long).
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    const bool reading = g.page && g.pageTab != kPageInfo;
    if (reading)
        handleLines(in);
    if ((in.upDown || turn) && count && !reading)
        at = std::clamp(at + in.upDown + turn * (visibleRows() - 1), 0, count - 1);
    const int tabTurn = in.down(platform::PadButton::RShoulder)   ? 1
                        : in.down(platform::PadButton::LShoulder) ? kGetTabs - 1
                                                                  : 0;
    if (tabTurn && g.page) {
        g.pageTab = (g.pageTab + (tabTurn == 1 ? 1 : kPageTabs - 1)) % kPageTabs;
        if (g.tab == kGetMine && g.pageTab == kPageReviews) // (the archive's only)
            g.pageTab = tabTurn == 1 ? kPageReadme : kPageInfo;
        g.linesOf.clear();
        sound("DSPSTOP");
        if (g.tab != kGetMine && g.pageTab != kPageInfo &&
            !hasDetails(list[static_cast<std::size_t>(at)]))
            getModsOnline(in.cancel);
        return nullptr;
    }
    if (tabTurn)
        g.tab = (g.tab + tabTurn) % kGetTabs;
    if (at != before || g.tab != tabBefore) {
        g.note.clear();
        uploadNote_.clear();
        g.armed = -1;
        g.stopArmed = g.leaveArmed = false;
        return nullptr;
    }
    if (in.back) {
        if (g.page) {
            g.page = false;
            return nullptr;
        }
        if (getModsBusy() && !g.leaveArmed) {
            g.stopArmed = g.leaveArmed = true;
            return nullptr;
        }
        closeGetMods();
        screen_ = Screen::List; // (SELECT on the list opens it)
        return nullptr;
    }
    if (g.leaveArmed && in.pressed)
        g.stopArmed = g.leaveArmed = false;
    // FILTER: Select on BEST, SEARCH and MY MODS (and BEST's Square).
    if (in.down(platform::PadButton::Select) && !g.page && g.tab != kGetAdd) {
        g.filtering = true;
        g.filterRow = 0;
        g.note.clear();
        sound("DSPISTOL");
        return nullptr;
    }
    if (g.tab == kGetMine)
        return handleMyMods(in);
    if (g.tab == kGetAdd)
        return nullptr;
    if (in.down(platform::PadButton::West) && !g.page && g.tab == kGetBest) {
        g.filtering = true;
        g.filterRow = 0;
        g.note.clear();
        sound("DSPISTOL");
    } else if (in.down(platform::PadButton::West) && !g.page) {
        searchMods(in.cancel);
    } else if (in.down(platform::PadButton::West) && !list.empty() &&
               isHere(list[static_cast<std::size_t>(at)])) {
        // (Something of it lost, or there is a newer one.)
        g.note.clear();
        getMod(list[static_cast<std::size_t>(at)], in.cancel);
    } else if (in.down(platform::PadButton::Start) && !list.empty()) {
        return startMod(list[static_cast<std::size_t>(at)], in.cancel);
    } else if (in.down(in.confirm) && !g.page && !list.empty()) {
        g.page = true;
        g.pageTab = kPageInfo;
    }
    return nullptr;
}

auto Launcher::drawFilterPanel(const Look& look, const std::vector<FilterRow>& rows, int at,
                               const std::string& what) -> void
{
    const int kLeft = (V_UiWidth() - 240) / 2, kRight = kLeft + 240;
    constexpr int kTop = 56;
    const int kBottom = kTop + 54 + static_cast<int>(rows.size()) * kRowHeight;
    const std::uint8_t* dark = &look.colormap[28 * 256];
    V_UiRemap(kLeft + 1, kTop + 1, kRight - kLeft - 2, kBottom - kTop - 2, dark);
    V_UiFill(kLeft, kTop, kRight - kLeft, 1, look.whiteIndex);
    V_UiFill(kLeft, kBottom - 1, kRight - kLeft, 1, look.whiteIndex);
    V_UiFill(kLeft, kTop, 1, kBottom - kTop, look.whiteIndex);
    V_UiFill(kRight - 1, kTop, 1, kBottom - kTop, look.whiteIndex);
    const std::string title = "FILTER";
    drawText(look, (V_UiWidth() - textWidth(look, title)) / 2, kTop + 6, title, look.gold);
    int y = kTop + 22;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i, y += kRowHeight) {
        const FilterRow& row = rows[static_cast<std::size_t>(i)];
        const bool selected = i == at;
        if (selected)
            drawText(look, kLeft + 6, y, ">", look.white);
        drawText(look, kLeft + 16, y, row.first, selected ? look.white : nullptr);
        const std::string value = "< " + row.second + " >";
        drawText(look, kRight - 10 - textWidth(look, value), y, value,
                 selected ? look.white : look.grey);
    }
    drawText(look, (V_UiWidth() - textWidth(look, what)) / 2, kBottom - 14, what, look.grey);
    drawFooter(look, {"",
                      Tone::Grey,
                      {{PadGlyph::UpDown, "CHOOSE"},
                       {PadGlyph::LeftRight, "CHANGE"},
                       {PadGlyph::Cross, "DONE"}}});
}

} // namespace engine::launcher
