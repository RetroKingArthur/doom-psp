// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS: MY GAMES: the player's own games (model/my_games):
// a game, a level pack and mods on it, under a name, in a tab (a label: a
// group's, as DOOM II, or the player's own). Each is listed as a game is,
// and plays as its game with that pack and those mods does: the same saves
// and progress.
//
#include "launcher/launcher_class.h"

#include <strings.h>

namespace engine::launcher {

namespace {

bool sameText(const std::string& a, const std::string& b)
{
    return strcasecmp(a.c_str(), b.c_str()) == 0;
}

// The one after (turn 1) or before (-1) `now` in `list`, around the ends
// (the first if `now` is not in it).
std::string turned(const std::vector<std::string>& list, const std::string& now, int turn)
{
    if (list.empty())
        return now;
    const auto at = std::find(list.begin(), list.end(), now);
    if (at == list.end())
        return list.front();
    const int n = static_cast<int>(list.size());
    return list[static_cast<std::size_t>((static_cast<int>(at - list.begin()) + turn + n) % n)];
}

} // namespace

auto Launcher::asMine(CatalogEntry& e, const MyGame& mine) -> void
{
    e.key = mine.key;
    e.title = mine.name;
    e.version.clear(); // (a row of its own, not its game's versions')
    e.named = true;
}

auto Launcher::placeMyGames() -> void
{
    myGames_.load();
    for (const MyGame& mine : myGames_) {
        CatalogEntry made;
        bool found = false;
        for (const CatalogGroup& g : catalog_.groups)
            for (const CatalogEntry& e : g.entries)
                if (!found && !e.named && e.key == mine.game) {
                    made = e;
                    found = true;
                }
        if (!found)
            continue; // (its game not here now: kept, said in MY GAMES)
        asMine(made, mine);
        auto group =
            std::find_if(catalog_.groups.begin(), catalog_.groups.end(),
                         [&](const CatalogGroup& g) { return sameText(g.title, mine.label); });
        if (group == catalog_.groups.end()) {
            catalog_.groups.push_back({mine.label, {}});
            group = std::prev(catalog_.groups.end());
        }
        group->entries.push_back(std::move(made));
    }
}

auto Launcher::relistMyGames() -> void
{
    // (The games as listed, without the player's: takeCatalog places them
    // again, and puts the mods on.)
    for (CatalogGroup& g : catalog_.groups) {
        g.entries.erase(std::remove_if(g.entries.begin(), g.entries.end(),
                                       [](const CatalogEntry& e) { return e.named; }),
                        g.entries.end());
        for (CatalogEntry& e : g.entries)
            if (const auto plain = plain_.find(e.key); plain != plain_.end())
                e = plain->second;
    }
    catalog_.groups.erase(std::remove_if(catalog_.groups.begin(), catalog_.groups.end(),
                                         [](const CatalogGroup& g) { return g.entries.empty(); }),
                          catalog_.groups.end());
    takeCatalog();
}

auto Launcher::myGameRows() const -> std::vector<std::vector<std::string>>
{
    std::vector<std::vector<std::string>> games;
    for (const Row& row : allRows_) {
        std::vector<std::string> editions;
        for (const CatalogEntry* e : row.versions)
            if (!e->named && !e->needs)
                editions.push_back(e->key);
        if (!editions.empty())
            games.push_back(std::move(editions));
    }
    return games;
}

auto Launcher::myGameChoices() const -> std::vector<std::string>
{
    std::vector<std::string> keys;
    for (const std::vector<std::string>& editions : myGameRows())
        keys.insert(keys.end(), editions.begin(), editions.end());
    return keys;
}

auto Launcher::draftEditions() const -> std::vector<std::string>
{
    for (std::vector<std::string>& editions : myGameRows())
        if (std::find(editions.begin(), editions.end(), draft_.game) != editions.end())
            return std::move(editions);
    return {};
}

auto Launcher::draftRows() const -> std::vector<int>
{
    std::vector<int> rows;
    for (int i = 0; i < kDraftRows; ++i)
        if (i != kDraftEdition || draftEditions().size() > 1)
            rows.push_back(i);
    return rows;
}

auto Launcher::draftMapChoices() const -> std::vector<std::string>
{
    std::vector<std::string> keys{""};
    if (plain_.count(draft_.game))
        for (const CatalogMaps* m : mapRows(plainOf(draft_.game)))
            if (m && !m->needs)
                keys.push_back(m->key);
    return keys;
}

auto Launcher::myLabels() const -> std::vector<std::string>
{
    std::vector<std::string> labels;
    const auto add = [&labels](const std::string& label) {
        if (!label.empty() && std::none_of(labels.begin(), labels.end(), [&](const std::string& l) {
                return sameText(l, label);
            }))
            labels.push_back(label);
    };
    for (const CatalogGroup& g : catalog_.groups)
        if (std::any_of(g.entries.begin(), g.entries.end(),
                        [](const CatalogEntry& e) { return !e.named && !e.needs; }))
            add(g.title);
    for (const MyGame& mine : myGames_)
        add(mine.label);
    add(draft_.label);
    return labels;
}

auto Launcher::groupOf(const std::string& key) const -> std::string
{
    for (const CatalogGroup& g : catalog_.groups)
        for (const CatalogEntry& e : g.entries)
            if (!e.named && e.key == key)
                return g.title;
    return "";
}

auto Launcher::draftEntry() const -> CatalogEntry
{
    const auto base = plain_.find(draft_.game);
    if (base == plain_.end())
        return {};
    std::vector<CatalogMod> mods;
    for (const std::string& key : draft_.mods)
        if (const CatalogMod* mod = findMod(key))
            mods.push_back(*mod);
    return D_GameWith(base->second, findMaps(draft_.maps), std::move(mods));
}

auto Launcher::draftNamed() -> void
{
    const CatalogEntry e = draftEntry();
    if (!draft_.named) {
        // (Its edition said, unless the original: the newer ones are the
        // others.)
        std::string name = e.title;
        if (!e.version.empty() && e.version != "ORIGINAL")
            name += " (" + e.version + ")";
        if (const std::string added = D_EntryTitle(e); added.size() > e.title.size())
            name += added.substr(e.title.size());
        draft_.name = D_CleanName(name, kMyNameLength);
    }
    if (!draft_.labelled)
        draft_.label = groupOf(draft_.game);
}

auto Launcher::openDraft(const MyGame* mine) -> void
{
    draft_ = MyDraft();
    if (mine) {
        draft_ = {mine->key,  mine->game,  modChoices_.maps(mine->key),
                  mine->name, mine->label, modChoices_.of(mine->key),
                  true,       true};
    } else {
        // (Made from the game chosen in the list, else the first.)
        const std::vector<std::string> games = myGameChoices();
        const MyGame* chosen = myGames_.find(entry().key);
        const std::string listed = chosen ? chosen->game : entry().key;
        draft_.game = std::find(games.begin(), games.end(), listed) != games.end() ? listed
                      : games.empty()                                              ? ""
                                                                                   : games.front();
        draftNamed();
    }
    draftRow_ = 0;
    draftNote_.clear();
    screen_ = Screen::MyGameEdit;
}

auto Launcher::draftGame(const std::string& key) -> void
{
    draft_.game = key;
    const std::vector<std::string> packs = draftMapChoices();
    if (std::find(packs.begin(), packs.end(), draft_.maps) == packs.end())
        draft_.maps.clear();
    const CatalogEntry& plain = plainOf(key);
    draft_.mods.erase(std::remove_if(draft_.mods.begin(), draft_.mods.end(),
                                     [&](const std::string& k) {
                                         const CatalogMod* mod = findMod(k);
                                         return !mod || !whyNot(*mod, plain).empty();
                                     }),
                      draft_.mods.end());
    draftNamed();
}

auto Launcher::typeName(const std::string& title, std::string& name, bool& chosen, std::size_t most,
                        bool fromNow) -> void
{
    std::string typed = fromNow ? name : std::string();
    if (!typeText(title, typed, most))
        return;
    typed = D_CleanName(typed, most);
    if (typed.empty())
        return;
    name = typed;
    chosen = true;
}

auto Launcher::saveDraft() -> void
{
    if (!plain_.count(draft_.game)) {
        draftNote_ = "ITS GAME IS NOT HERE";
        return;
    }
    for (const MyGame& mine : myGames_)
        if (mine.key != draft_.key && sameText(mine.name, draft_.name)) {
            draftNote_ = "ANOTHER GAME IS CALLED " + draft_.name;
            return;
        }
    const MyGame made{draft_.key.empty() ? myGames_.newKey() : draft_.key, draft_.name, draft_.game,
                      draft_.label};
    auto at = std::find_if(myGames_.begin(), myGames_.end(),
                           [&](const MyGame& g) { return g.key == made.key; });
    if (at == myGames_.end())
        at = myGames_.insert(myGames_.end(), made);
    else
        *at = made;
    myRow_ = static_cast<int>(at - myGames_.begin());
    myGames_.save();
    modChoices_.setAll(made.key, draft_.maps, draft_.mods);
    modChoices_.save();
    I_Printf("launcher: my game %s: %s in %s\n", made.key.c_str(), made.name.c_str(),
             made.label.c_str());
    relistMyGames();
    sound("DSPISTOL");
    screen_ = Screen::MyGames;
}

auto Launcher::drawMyGames(const Look& look) -> void
{
    const std::string heading = "MY GAMES";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const int count = static_cast<int>(myGames_.size());
    if (count == 0) {
        drawText(look, 28, kListTop, "NO GAMES OF YOUR OWN YET", look.white);
        drawText(look, 28, kListTop + kRowHeight,
                 button(PadGlyph::Triangle) + " MAKES ONE: A GAME, MAPS, MODS", look.grey);
    }
    const int right = SCREENWIDTH - 12;
    const int first = std::clamp(myRow_ - kVisibleRows + 2, 0, std::max(0, count - kVisibleRows));
    for (int r = 0; r < kVisibleRows && first + r < count; ++r) {
        const int i = first + r;
        const MyGame& mine = myGames_[static_cast<std::size_t>(i)];
        const int y = kListTop + r * kRowHeight;
        const bool selected = i == myRow_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        const bool here = plain_.count(mine.game) != 0;
        const std::string label = here ? mine.label : "ITS GAME IS NOT HERE";
        const int labelX = right - textWidth(look, label);
        drawText(look, labelX, y, label, selected && here ? look.white : look.grey);
        drawText(look, 28, y, fit(look, mine.name, labelX - 8 - 28),
                 !here      ? look.grey
                 : selected ? look.white
                            : nullptr);
    }
    std::string note = "EACH IN ITS LABEL'S TAB";
    if (deleteArmed_ >= 0 && deleteArmed_ < count)
        note = button(PadGlyph::Square) + " AGAIN DELETES " +
               myGames_[static_cast<std::size_t>(deleteArmed_)].name;
    drawFooter(look, {note,
                      deleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                      {{PadGlyph::Triangle, myGameChoices().empty() ? "" : "NEW GAME"},
                       {PadGlyph::Square, count ? "DELETE" : ""},
                       {V_ConfirmButton(), count ? "EDIT" : ""},
                       {V_BackButton(), "BACK"}}});
}

auto Launcher::drawMyGameEdit(const Look& look) -> void
{
    if (screen_ == Screen::MyGameMods) {
        const std::string heading = "MODS";
        drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
        drawModList(look, plainOf(draft_.game), draft_.mods, {PadGlyph::Start, ""});
        return;
    }
    const std::string heading = draft_.key.empty() ? "NEW GAME" : "EDIT GAME";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const CatalogEntry e = draftEntry();
    const bool here = plain_.count(draft_.game) != 0;
    const CatalogMaps* maps = findMaps(draft_.maps);
    const bool packs = draftMapChoices().size() > 1;
    std::string mods = draft_.mods.empty() ? "NONE" : std::to_string(draft_.mods.size()) + " ON";
    if (draft_.mods.size() == 1)
        if (const CatalogMod* mod = findMod(draft_.mods.front()))
            mods = mod->title;
    const std::string values[kDraftRows] = {
        !here ? "NOT HERE" : "< " + e.title + " >",
        "< " + e.version + " >",
        !packs ? "ITS OWN LEVELS" : "< " + (maps ? maps->title : "ITS OWN LEVELS") + " >",
        mods,
        draft_.name,
        "< " + draft_.label + " >",
        ""};
    static const char* const kLabels[kDraftRows] = {"GAME", "EDITION", "MAPS", "MODS",
                                                    "NAME", "LABEL",   "SAVE"};
    const int right = SCREENWIDTH - 12;
    const std::vector<int> rows = draftRows();
    draftRow_ = std::clamp(draftRow_, 0, static_cast<int>(rows.size()) - 1);
    const int chosen = rows[static_cast<std::size_t>(draftRow_)];
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const int i = rows[static_cast<std::size_t>(r)];
        const int y = kListTop + r * kRowHeight;
        const bool selected = i == chosen;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, kLabels[i], selected ? look.white : nullptr);
        const int room = right - 28 - textWidth(look, kLabels[i]) - 12;
        const bool pencil = i == kDraftName;
        const std::string value = fit(look, values[i], room - (pencil ? 14 : 0));
        const int end = pencil ? right - 10 : right;
        drawText(look, end - textWidth(look, value), y, value, selected ? look.white : look.grey);
        if (pencil)
            drawPencil(look, right - 9, y);
    }
    static const char* const kNotes[kDraftRows] = {"THE GAME IT IS MADE FROM",
                                                   "WHICH RELEASE OF IT",
                                                   "ITS LEVELS: THE GAME'S OWN, OR A LEVEL PACK",
                                                   "THE GAMEPLAY MODS ON IT",
                                                   "AS IT IS LISTED",
                                                   "THE TAB IT IS IN: A GAME'S, OR A NEW ONE",
                                                   "SAVES: AS ITS GAME'S WITH THESE"};
    const bool turns = chosen == kDraftGame || chosen == kDraftEdition ||
                       (chosen == kDraftMaps && packs) || chosen == kDraftLabel;
    static const char* const kConfirm[kDraftRows] = {"",     "",          "",    "CHOOSE",
                                                     "EDIT", "NEW LABEL", "SAVE"};
    drawFooter(look, {draftNote_.empty() ? std::string(kNotes[chosen]) : draftNote_,
                      draftNote_.empty() ? Tone::Grey : Tone::Gold,
                      {{PadGlyph::LeftRight, turns ? "CHANGE" : ""},
                       {V_ConfirmButton(), kConfirm[chosen]},
                       {V_BackButton(), "BACK"}}});
}

// Screen::MyGames's buttons.
auto Launcher::handleMyGames(const Input& in) -> const CatalogEntry*
{
    // Triangle makes one, Cross edits, Square deletes (pressed again: a
    // slip is not a loss).
    const int count = static_cast<int>(myGames_.size());
    const int before = myRow_;
    myRow_ = std::clamp(myRow_ + in.upDown, 0, std::max(0, count - 1));
    if (myRow_ != before)
        deleteArmed_ = -1;
    if (in.down(platform::PadButton::North)) {
        if (!myGameChoices().empty())
            openDraft(nullptr);
        deleteArmed_ = -1;
    } else if (in.down(in.confirm) && count > 0) {
        deleteArmed_ = -1;
        openDraft(&myGames_[static_cast<std::size_t>(myRow_)]);
    } else if (in.down(platform::PadButton::West) && count > 0) {
        if (deleteArmed_ == myRow_) {
            const std::string key = myGames_[static_cast<std::size_t>(myRow_)].key;
            myGames_.erase(myGames_.begin() + myRow_);
            myGames_.save();
            modChoices_.forget(key);
            modChoices_.save();
            relistMyGames();
            myRow_ = std::clamp(myRow_, 0, std::max(0, static_cast<int>(myGames_.size()) - 1));
            deleteArmed_ = -1;
            sound("DSPISTOL");
        } else {
            deleteArmed_ = myRow_;
        }
    } else if (in.down(in.cancel)) {
        deleteArmed_ = -1;
        screen_ = Screen::Options;
    }
    return nullptr;
}

// Screen::MyGameEdit's buttons.
auto Launcher::handleMyGameEdit(const Input& in) -> const CatalogEntry*
{
    // GAME, EDITION, MAPS and LABEL: left/right; MODS: Cross, their
    // list; NAME: Cross, the keyboard; LABEL: Cross, a new one typed; SAVE:
    // Cross, or START anywhere.
    const std::vector<int> rows = draftRows();
    draftRow_ = std::clamp(draftRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const int row = rows[static_cast<std::size_t>(draftRow_)];
    if (in.upDown)
        draftNote_.clear();
    const int turn = in.down(platform::PadButton::Right)  ? 1
                     : in.down(platform::PadButton::Left) ? -1
                                                          : 0;
    if (row == kDraftGame && turn) {
        // (Another game: in the same edition, if it has one so named.)
        const std::vector<std::vector<std::string>> games = myGameRows();
        std::vector<std::string> firsts;
        firsts.reserve(games.size());
        for (const std::vector<std::string>& editions : games)
            firsts.push_back(editions.front());
        const std::vector<std::string> now = draftEditions();
        const std::string first = turned(firsts, now.empty() ? "" : now.front(), turn);
        const std::string version = plain_.count(draft_.game) ? plainOf(draft_.game).version : "";
        std::string key = first;
        for (const std::vector<std::string>& editions : games)
            if (editions.front() == first)
                for (const std::string& k : editions)
                    if (plainOf(k).version == version)
                        key = k;
        draftGame(key);
        sound("DSSTNMOV");
    } else if (row == kDraftEdition && turn) {
        draftGame(turned(draftEditions(), draft_.game, turn));
        sound("DSSTNMOV");
    } else if (row == kDraftMaps && turn && draftMapChoices().size() > 1) {
        draft_.maps = turned(draftMapChoices(), draft_.maps, turn);
        draftNamed();
        sound("DSSTNMOV");
    } else if (row == kDraftLabel && turn) {
        draft_.label = turned(myLabels(), draft_.label, turn);
        draft_.labelled = true;
        sound("DSSTNMOV");
    } else if (row == kDraftMods && in.down(in.confirm) && plain_.count(draft_.game)) {
        modRow_ = 0;
        screen_ = Screen::MyGameMods;
    } else if (row == kDraftName && in.down(in.confirm)) {
        typeName("ITS NAME", draft_.name, draft_.named, kMyNameLength);
    } else if (row == kDraftLabel && in.down(in.confirm)) {
        typeName("NEW LABEL", draft_.label, draft_.labelled, kMyLabelLength, false);
    } else if ((row == kDraftSave && in.down(in.confirm)) || in.down(platform::PadButton::Start)) {
        saveDraft();
    } else if (in.down(in.cancel)) {
        screen_ = Screen::MyGames;
    }
    return nullptr;
}

// Screen::MyGameMods's buttons.
auto Launcher::handleMyGameMods(const Input& in) -> const CatalogEntry*
{
    if (const CatalogMod* mod = modTurned(in, plainOf(draft_.game))) {
        const auto at = std::find(draft_.mods.begin(), draft_.mods.end(), mod->key);
        if (at == draft_.mods.end())
            draft_.mods.push_back(mod->key);
        else
            draft_.mods.erase(at);
        draftNamed();
        sound("DSSTNMOV");
    }
    if (in.down(in.cancel))
        screen_ = Screen::MyGameEdit;
    return nullptr;
}

} // namespace engine::launcher
