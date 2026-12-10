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

auto Launcher::markedEntry() const -> const CatalogEntry*
{
    for (const Row& row : allRows_)
        for (const CatalogEntry* e : row.versions)
            if (!playing_.empty() && e->key == playing_)
                return e;
    return nullptr;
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
    const int count = static_cast<int>(tabs_.size());
    tab_ = (tab_ + direction + count) % count;
}

auto Launcher::drawTabs(const Look& look) -> void
{
    std::vector<std::string> titles;
    titles.reserve(tabs_.size());
    for (const Tab& t : tabs_)
        titles.push_back(t.title);
    drawTabBar(look, titles, tab_);
}

auto Launcher::drawTabBar(const Look& look, const std::vector<std::string>& titles, int current)
    -> void
{
    constexpr int gap = kTabGap;
    const int count = static_cast<int>(titles.size());
    auto width = [&](int g) { return textWidth(look, titles[static_cast<std::size_t>(g)]); };
    const int shoulder = V_ButtonAdvance(V_ButtonChar(PadGlyph::L), true) - 1;
    const int buttonRoom = 4 + shoulder + 6; // a button and a gap, each side
    const int kSpace = SCREENWIDTH - 2 * buttonRoom;
    int first = current;
    int last = current;
    int used = width(current);
    for (bool grew = true; grew;) {
        grew = false;
        if (last + 1 < count && used + gap + width(last + 1) <= kSpace) {
            used += gap + width(++last);
            grew = true;
        }
        if (first > 0 && used + gap + width(first - 1) <= kSpace) {
            used += gap + width(--first);
            grew = true;
        }
    }
    int x = (SCREENWIDTH - used) / 2;
    for (int g = first; g <= last; ++g) {
        const bool shown = g == current;
        drawText(look, x, kTabsTop, titles[static_cast<std::size_t>(g)],
                 shown ? look.white : look.grey);
        if (shown) {
            // Underlined.
            const std::uint8_t underline = look.whiteIndex;
            for (int ux = x; ux < x + width(g); ++ux)
                screens[0][(kTabsTop + 9) * SCREENWIDTH + ux] = underline;
        }
        x += width(g) + gap;
    }
    if (count > 1) {
        const byte* pal = look.playpal.data();
        V_DrawButton(4, kTabsTop, V_ButtonChar(PadGlyph::L), pal, true);
        V_DrawButton(SCREENWIDTH - 4 - shoulder, kTabsTop, V_ButtonChar(PadGlyph::R), pal, true);
    }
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

    // Cross: its DETAILS; Start plays it; Select plays the game
    // marked CURRENTLY PLAYING, wherever the list is.
    if (in.down(in.confirm)) {
        openDetails();
    } else if (in.down(platform::PadButton::Start) && !entry().needs) {
        showStarting(entry());
        return &entry();
    } else if (in.down(platform::PadButton::Select)) {
        if (const CatalogEntry* marked = markedEntry(); marked && !marked->needs) {
            showStarting(*marked);
            return marked;
        }
    }
    return nullptr;
}

} // namespace engine::launcher
