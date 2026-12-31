// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: The list: its tabs, rows and versions, the game CURRENTLY PLAYING.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::tab() -> Tab&
{
    return tabs_[static_cast<std::size_t>(tab_)];
}

auto Launcher::currentRow() -> const Row&
{
    return tab().rows[static_cast<std::size_t>(tab().selected)];
}

auto Launcher::versionOf(const Row& row) -> int
{
    const auto found = version_.find(row.versions[0]->key);
    const int v = found == version_.end() ? 0 : found->second;
    return std::clamp(v, 0, static_cast<int>(row.versions.size()) - 1);
}

auto Launcher::entryOf(const Row& row) -> const CatalogEntry&
{
    for (const CatalogEntry* e : row.versions)
        if (!playing_.empty() && e->key == playing_)
            return *e; // CURRENTLY PLAYING: the version marked
    return *row.versions[static_cast<std::size_t>(versionOf(row))];
}

auto Launcher::entry() -> const CatalogEntry&
{
    return entryOf(currentRow());
}

auto Launcher::switchVersion(int direction) -> void
{
    const Row& row = currentRow();
    const int count = static_cast<int>(row.versions.size());
    version_[row.versions[0]->key] = (versionOf(row) + direction + count) % count;
}

auto Launcher::showPlaying() -> void
{
    std::vector<Row> rows;
    playingRow_ = -1;
    for (const Row& row : allRows_)
        for (const CatalogEntry* e : row.versions)
            if (!playing_.empty() && e->key == playing_ && playingRow_ < 0) {
                rows.push_back({&playingHeading_, {}});
                rows.push_back(row);
                playingRow_ = 1;
            }
    rows.insert(rows.end(), allRows_.begin(), allRows_.end());
    tabs_[0].rows = std::move(rows);
}

// A newer version known, nothing of it under way, LATER not answered.
auto Launcher::updateOffered() const -> bool
{
    return updater_.newer() && !updater_.ready() && !updater_.busy() && !updateLater_;
}

auto Launcher::isPlaying(const Row& row) const -> bool
{
    return std::any_of(row.versions.begin(), row.versions.end(),
                       [&](const CatalogEntry* e) { return e->key == playing_; });
}

auto Launcher::togglePlaying() -> void
{
    const Row& row = currentRow();
    const CatalogEntry& chosen = entryOf(row);
    if (!row.isGame() || chosen.needs)
        return;
    const CatalogEntry* const game = row.versions[0];
    playing_ = isPlaying(row) && playing_ == chosen.key ? std::string() : chosen.key;
    if (playing_.empty())
        platform::fileSystem().remove(playingPath());
    else
        M_WriteFile(playingPath().c_str(), playing_.data(), static_cast<int>(playing_.size()));
    showPlaying();
    // In ALL the rows moved: back on the game, in its group.
    Tab& all = tabs_[0];
    const int from = playingRow_ >= 0 ? playingRow_ + 1 : 0;
    for (int i = from; i < static_cast<int>(all.rows.size()); ++i)
        if (!all.rows[static_cast<std::size_t>(i)].versions.empty() &&
            all.rows[static_cast<std::size_t>(i)].versions[0] == game) {
            all.selected = i;
            break;
        }
}

auto Launcher::switchTab(int direction) -> void
{
    tab_ = V_TurnTab(tab_, direction, static_cast<int>(tabs_.size()));
}

auto Launcher::drawTabs(const Look& look) -> void
{
    std::vector<std::string> titles;
    titles.reserve(tabs_.size());
    for (const Tab& t : tabs_)
        titles.push_back(t.title);
    V_DrawTopTabs(titles, tab_, fontOn(look), true);
}

auto Launcher::fontOn(const Look& look) -> V_Font
{
    return {look.playpal.data(), [&look](const std::string& text) { return textWidth(look, text); },
            [&look](int x, int y, const std::string& text, V_Tone tone) {
                drawText(look, x, y, text,
                         tone == V_Tone::White  ? look.white
                         : tone == V_Tone::Gold ? look.gold
                         : tone == V_Tone::Grey ? look.grey
                                                : nullptr);
            },
            &look.colormap[22 * 256]};
}

auto Launcher::drawTabBar(const Look& look, const std::vector<std::string>& titles, int current,
                          int y) -> void
{
    V_DrawTabs(titles, current, fontOn(look), y);
    // (A line under them, as the game's settings page has.)
    V_DrawTabLine(y + kTabLineBelow, look.playpal.data());
}

auto Launcher::findEntry(const std::string& key) const -> const CatalogEntry*
{
    for (const Row& row : allRows_)
        for (const CatalogEntry* e : row.versions)
            if (e->key == key)
                return e;
    return nullptr;
}

// the list (Screen::List)'s buttons.
auto Launcher::handleList(const Input& in) -> const CatalogEntry*
{
    // UPDATE TO X.Y.Z? (the list's SELECT): UPDATE, downloaded and put in
    // place on UPDATE's page (its progress, then RESTART NOW?); LATER, not
    // asked again till the next start.
    if (updateAsked_) {
        if (in.down(in.confirm)) {
            updateAsked_ = false;
            sound("DSPISTOL");
            const platform::PadButton cancel = in.cancel;
            screen_ = Screen::Update;
            updateRow_ = 0;
            restartAnswered_ = false;
            updater_.startDownload([this, cancel]() { return bringUpWifi(cancel); });
        } else if (in.back) {
            updateAsked_ = false;
            updateLater_ = true;
            sound("DSSWTCHN");
        }
        return nullptr;
    }
    if (in.upDown)
        step(in.upDown);
    // L/R: the tab. Left/right: the version, on a game with
    // several (elsewhere nothing).
    if (in.down(platform::PadButton::LShoulder))
        switchTab(-1);
    if (in.down(platform::PadButton::RShoulder))
        switchTab(+1);
    // (The game CURRENTLY PLAYING keeps its version: unmark it
    // first.)
    if (currentRow().versions.size() > 1 && !isPlaying(currentRow())) {
        if (in.down(platform::PadButton::Left))
            switchVersion(-1);
        if (in.down(platform::PadButton::Right))
            switchVersion(+1);
    }
    if (in.down(platform::PadButton::North))
        screen_ = Screen::Options;
    // Square: CURRENTLY PLAYING; the back button (Circle; Cross
    // where Circle confirms): ONLINE, to join a game or host one.
    if (in.down(platform::PadButton::West))
        togglePlaying();
    if (in.down(in.cancel))
        openMultiplayer(false);

    // Cross: its DETAILS; Start plays it; Select, a newer version known:
    // UPDATE TO X.Y.Z?
    if (in.down(in.confirm)) {
        openDetails();
    } else if (in.down(platform::PadButton::Start) && !entry().needs) {
        showStarting(entry());
        return &entry();
    } else if (in.down(platform::PadButton::Select) && updateOffered()) {
        updateAsked_ = true;
        sound("DSSWTCHN");
    }
    return nullptr;
}

} // namespace engine::launcher
