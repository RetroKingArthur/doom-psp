// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS: GET MODS: level packs and mods from the idgames
// archive (getmods/archive), fetched by the console itself: BEST, those
// checked to play here; SEARCH, the whole archive. Cross: one's page; Start:
// fetched (HTTPS), unpacked into WADS/ (getmods/zip_install), and in the
// games' MAPS and MODS once the screen is left (the launcher looks at its
// files again: startup.cpp).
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
}

auto Launcher::getModsList() const -> const std::vector<ArchiveMod>&
{
    return getMods_.tab == 0 ? getMods_.checked : getMods_.found;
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
    std::string words = getMods_.words;
    if (!platform::input().editText("SEARCH THE IDGAMES ARCHIVE", words, 40) ||
        words.find_first_not_of(' ') == std::string::npos)
        return;
    getMods_.tab = 1;
    getMods_.words = words;
    getMods_.note.clear();
    if (!getModsOnline(cancel))
        return;
    I_Printf("get mods: searching for %s\n", words.c_str());
    getMods_.found.clear();
    getMods_.row[1] = 0;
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
    filesChanged_ = true;
    ++getMods_.taken;
    endGetJob("YOU GOT " + title + "!", true);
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
    at = std::clamp(at, 0, std::max(0, static_cast<int>(list.size()) - 1));
    const ArchiveMod* chosen = list.empty() ? nullptr : &list[static_cast<std::size_t>(at)];
    if (getMods_.page && chosen) {
        drawGetPage(look, *chosen);
    } else {
        const std::string heading = "GET MODS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        drawTabBar(look, {"BEST", "SEARCH"}, getMods_.tab);
        if (list.empty()) {
            drawText(look, 28, kListTop + kRowHeight * 2, "THE WHOLE IDGAMES ARCHIVE, BY TITLE",
                     nullptr);
            drawText(look, 28, kListTop + kRowHeight * 4,
                     button(PadGlyph::Square) + " TYPES WHAT TO LOOK FOR", look.grey);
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
        footer.note = !status_.empty()         ? status_
                      : !getMods_.note.empty() ? getMods_.note
                      : getMods_.page          ? ""
                      : getMods_.tab == 0      ? "THE BEST RATED: ALL CHECKED TO LOAD HERE"
                      : chosen                 ? "FOR " + upperCase(getMods_.words)
                                               : "";
        footer.tone = !getMods_.note.empty() && status_.empty()
                          ? (getMods_.good ? Tone::Gold : Tone::Warn)
                          : Tone::Grey;
        footer.hints = {{V_ConfirmButton(), getMods_.page ? "" : "INFO", "", !chosen},
                        {PadGlyph::Square, getMods_.page ? "" : "SEARCH"},
                        {V_BackButton(), "BACK"},
                        {PadGlyph::Start, get ? (isHere(*chosen) ? "GET AGAIN" : "GET IT") : ""}};
    }
    drawFooter(look, footer);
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
    int& at = getMods_.row[getMods_.tab];
    if (in.upDown && !list.empty()) {
        at = std::clamp(at + in.upDown, 0, static_cast<int>(list.size()) - 1);
        getMods_.note.clear();
    }
    // (A page at a time: the list is long.)
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    if (turn && !list.empty())
        at = std::clamp(at + turn * (kVisibleRows - 1), 0, static_cast<int>(list.size()) - 1);
    if (!getMods_.page &&
        (in.down(platform::PadButton::LShoulder) || in.down(platform::PadButton::RShoulder))) {
        getMods_.tab ^= 1;
        getMods_.note.clear();
    } else if (in.down(platform::PadButton::West) && !getMods_.page) {
        searchMods(in.cancel);
    } else if (in.down(platform::PadButton::Start) && !list.empty()) {
        fetchMod(list[static_cast<std::size_t>(at)], in.cancel);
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
        rescan_ = filesChanged_; // (run() ends: the catalogue made again)
    }
    return nullptr;
}

} // namespace engine::launcher
