// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS: MY GAMES: the player's own games (model/my_games):
// a game, a level pack and mods on it, under a name, in a tab (a label: a
// group's, as DOOM II, or the player's own). Each is listed as a game is,
// and plays as its game with that pack and those mods does: the same saves
// and progress.
//
#include "launcher/launcher_class.h"

#include "launcher/games/install/installation.h"
#include "launcher/games/wad_reader.h"

#include <strings.h>

namespace engine::launcher {

namespace {

bool sameText(const std::string& a, const std::string& b)
{
    return strcasecmp(a.c_str(), b.c_str()) == 0;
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
        // (Its edition said, unless CLASSIC: the newer ones are the
        // others.)
        std::string name = e.title;
        if (!e.version.empty() && e.edition != kEditionClassic)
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
        draft_ = {mine->key,   mine->game,       modChoices_.maps(mine->key), mine->name,
                  mine->label, mine->background, modChoices_.of(mine->key),   true,
                  true};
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
                      draft_.label, draft_.background};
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
    const int count = static_cast<int>(myGames_.size());
    if (count == 0) {
        drawText(look, 28, listTop(), "NO GAMES OF YOUR OWN YET", look.white);
        drawText(look, 28, listTop() + kRowHeight,
                 button(PadGlyph::Triangle) + " MAKES ONE: A GAME, MAPS, MODS", look.grey);
    }
    const int right = V_UiWidth() - 12;
    const int first = std::clamp(myRow_ - visibleRows() + 2, 0, std::max(0, count - visibleRows()));
    for (int r = 0; r < visibleRows() && first + r < count; ++r) {
        const int i = first + r;
        const MyGame& mine = myGames_[static_cast<std::size_t>(i)];
        const int y = listTop() + r * kRowHeight;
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

auto Launcher::myPicks() const -> std::vector<Pick>
{
    std::vector<Pick> picks;
    const bool here = plain_.count(draft_.game) != 0;
    switch (pickOf_) {
    case kDraftGame:
        for (const std::vector<std::string>& editions : myGameRows()) {
            const CatalogEntry& plain = plainOf(editions.front());
            Pick p;
            p.name = plain.title;
            p.on = std::find(editions.begin(), editions.end(), draft_.game) != editions.end();
            p.value = p.on ? "ON" : "";
            p.picture = "g" + plain.key;
            p.files = gameFiles(plain);
            p.title = plain.title;
            p.details = {groupOf(plain.key), plain.detail};
            p.note = editions.size() > 1 ? std::to_string(editions.size()) + " EDITIONS: ONE NEXT"
                                         : "THE GAME IT IS MADE FROM";
            picks.push_back(std::move(p));
        }
        break;
    case kDraftEdition:
        for (const std::string& key : draftEditions()) {
            const CatalogEntry& plain = plainOf(key);
            Pick p;
            p.name = kEditionNames[plain.edition];
            p.on = key == draft_.game;
            p.value = p.on ? "ON" : "";
            p.picture = "g" + key;
            p.files = gameFiles(plain);
            p.title = plain.title;
            p.details = {plain.detail}; // ("BFG: 33 MAPS")
            p.note = "WHICH RELEASE OF IT";
            picks.push_back(std::move(p));
        }
        break;
    case kDraftMaps:
        if (here)
            picks = mapPicks(plainOf(draft_.game), draft_.maps);
        break;
    case kDraftMods:
        if (here)
            picks = modPicks(plainOf(draft_.game), draft_.mods);
        break;
    case kDraftLabel: {
        for (const std::string& label : myLabels()) {
            Pick p;
            p.name = label;
            p.on = sameText(label, draft_.label);
            p.value = p.on ? "ON" : "";
            p.title = label;
            const bool games = std::any_of(
                catalog_.groups.begin(), catalog_.groups.end(), [&](const CatalogGroup& g) {
                    return sameText(g.title, label) &&
                           std::any_of(g.entries.begin(), g.entries.end(),
                                       [](const CatalogEntry& e) { return !e.named; });
                });
            p.details = {games ? "THE GAMES' TAB" : "YOUR OWN LABEL"};
            p.note = "THE TAB IT IS LISTED IN";
            picks.push_back(std::move(p));
        }
        Pick typed;
        typed.name = typed.title = "NEW LABEL";
        typed.details = {"TYPED ON THE KEYBOARD"};
        typed.note = "A TAB OF YOUR OWN, AFTER THE OTHERS";
        picks.push_back(std::move(typed));
        break;
    }
    case kDraftBackground:
        for (const std::string& background : backgrounds_) {
            Pick p;
            p.name = backgroundName(background);
            p.on = background == draft_.background;
            p.value = p.on ? "ON" : "";
            p.title = p.name;
            const std::string id = background.substr(background.find(':') + 1);
            if (background.empty() || background.compare(0, 2, "g:") == 0) {
                const std::string key = background.empty() ? draft_.game : id;
                if (plain_.count(key)) {
                    p.picture = "g" + key;
                    p.files = gameFiles(plainOf(key));
                    p.details = {background.empty() ? "ITS GAME'S TITLE" : "A GAME'S TITLE",
                                 plainOf(key).detail};
                }
            } else if (background.compare(0, 2, "w:") == 0) {
                const CatalogMaps* maps = findMaps(id);
                const CatalogMod* mod = findMod(id);
                p.picture = "w" + id;
                p.files = maps ? maps->files : mod ? mod->files : std::vector<std::string>();
                p.details = {maps ? "A LEVEL PACK'S TITLE" : "A MOD'S TITLE"};
            } else {
                p.details = {"YOUR PICTURE", "BACKGROUNDS/" + id};
            }
            p.note = "SHOWN BEHIND IT AS YOU CHOOSE";
            picks.push_back(std::move(p));
        }
        break;
    default:
        break;
    }
    return picks;
}

auto Launcher::listBackgrounds() -> void
{
    backgrounds_ = {""};
    for (const std::vector<std::string>& editions : myGameRows())
        for (const std::string& key : editions)
            backgrounds_.push_back("g:" + key);
    const auto titled = [this](const std::string& key, const std::vector<std::string>& files) {
        auto known = titled_.find(key);
        if (known == titled_.end()) {
            bool has = false;
            for (const std::string& file : files) {
                WadReader wad(file);
                has = has || wad.size("TITLEPIC") > 0 || wad.size("INTERPIC") > 0;
            }
            known = titled_.emplace(key, has).first;
        }
        return known->second;
    };
    for (const CatalogMaps& m : catalog_.maps)
        if (!m.needs && titled(m.key, m.files))
            backgrounds_.push_back("w:" + m.key);
    for (const CatalogMod& m : catalog_.mods)
        if (!m.needs && titled(m.key, m.files))
            backgrounds_.push_back("w:" + m.key);
    std::vector<std::string> pngs;
    for (const std::string& name : platform::fileSystem().list(Installation::backgroundsFolder()))
        if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".png") == 0)
            pngs.push_back("png:" + name);
    std::sort(pngs.begin(), pngs.end());
    backgrounds_.insert(backgrounds_.end(), pngs.begin(), pngs.end());
    // (One chosen before and gone since: listed, so it stays as it is.)
    if (std::find(backgrounds_.begin(), backgrounds_.end(), draft_.background) ==
        backgrounds_.end())
        backgrounds_.push_back(draft_.background);
}

auto Launcher::backgroundName(const std::string& background) const -> std::string
{
    if (background.empty())
        return "ITS GAME'S";
    const std::string id = background.substr(background.find(':') + 1);
    if (background.compare(0, 2, "g:") == 0) {
        if (!plain_.count(id))
            return "A GAME NOT HERE";
        const CatalogEntry& game = plainOf(id);
        return game.title + (game.version.empty() ? "" : " (" + game.version + ")");
    }
    if (background.compare(0, 2, "w:") == 0) {
        const CatalogMaps* maps = findMaps(id);
        const CatalogMod* mod = findMod(id);
        return maps ? maps->title : mod ? mod->title : "A MOD NOT HERE";
    }
    return upperCase(id.substr(0, id.size() - 4)); // (without .png)
}

auto Launcher::lookFor(const std::string& iwad, const std::string& background) -> const Look&
{
    if (background.empty())
        return lookOf(iwad);
    const std::string id = background.substr(background.find(':') + 1);
    if (background.compare(0, 2, "g:") == 0)
        return plain_.count(id) ? lookOf(plainOf(id).iwad) : lookOf(iwad);
    auto& slot = backgroundLooks_[iwad + "|" + background + "|" + std::to_string(V_UiWidth())];
    if (slot)
        return *slot;
    const Look& base = lookOf(iwad);
    slot = std::make_unique<Look>(base);
    if (!base.ok)
        return *slot;
    std::vector<std::uint8_t> picture;
    if (background.compare(0, 2, "w:") == 0) {
        // (The last of its files with one: what the game would show.)
        const CatalogMaps* maps = findMaps(id);
        const CatalogMod* mod = findMod(id);
        const std::vector<std::string> files = maps  ? maps->files
                                               : mod ? mod->files
                                                     : std::vector<std::string>();
        for (const std::string& file : files) {
            WadReader wad(file);
            for (const char* name : {"TITLEPIC", "INTERPIC"})
                if (wad.size(name) > 0) {
                    picture = wad.read(name);
                    break;
                }
        }
    } else {
        picture = pngPicture(Installation::backgroundsFolder() + id, base, V_UiWidth());
    }
    if (!picture.empty())
        slot->picture = std::move(picture);
    return *slot;
}

auto Launcher::shownLook() -> const Look&
{
    std::string iwad = entry().iwad, background;
    const bool editing = screen_ == Screen::MyGameEdit || screen_ == Screen::MyGamePick;
    if (editing && plain_.count(draft_.game)) {
        iwad = plainOf(draft_.game).iwad;
        background = draft_.background;
        if (screen_ == Screen::MyGamePick && pickOf_ == kDraftBackground && !backgrounds_.empty())
            background = backgrounds_[static_cast<std::size_t>(
                std::clamp(pickRow_, 0, static_cast<int>(backgrounds_.size()) - 1))];
    } else if (screen_ == Screen::MyGames && myRow_ < static_cast<int>(myGames_.size())) {
        const MyGame& mine = myGames_[static_cast<std::size_t>(myRow_)];
        if (plain_.count(mine.game)) {
            iwad = plainOf(mine.game).iwad;
            background = mine.background;
        }
    } else if (const MyGame* mine = entry().named ? myGames_.find(entry().key) : nullptr) {
        background = mine->background;
    }
    const Look& look = lookFor(iwad, background);
    return look.ok ? look : lookOf(fallback_);
}

auto Launcher::widestArt(const Look& look) -> const std::vector<std::uint8_t>&
{
    const CatalogEntry& shown = entry();
    if (&look != &lookOf(shown.iwad)) // (a background of its own: that)
        return look.picture;
    const std::vector<std::uint8_t>* best = &look.picture;
    int widest = artWidth(look.picture);
    for (const Row& row : allRows_) {
        if (std::none_of(row.versions.begin(), row.versions.end(),
                         [&shown](const CatalogEntry* e) { return e->key == shown.key; }))
            continue;
        for (const CatalogEntry* e : row.versions) {
            const Look& other = lookOf(e->iwad);
            // (Its colours the same: its indices drawn in this one's.)
            if (other.ok && other.playpal == look.playpal && artWidth(other.picture) > widest) {
                best = &other.picture;
                widest = artWidth(other.picture);
            }
        }
        break;
    }
    return *best;
}

auto Launcher::pickFor(int picked) -> void
{
    const auto at = static_cast<std::size_t>(picked);
    switch (pickOf_) {
    case kDraftGame: {
        // (In the edition it was, if it has it; several: EDITION's list
        // next.)
        const std::vector<std::string> editions = myGameRows()[at];
        const int edition = plain_.count(draft_.game) ? plainOf(draft_.game).edition : 0;
        std::string key = editions.front();
        for (const std::string& k : editions)
            if (plainOf(k).edition == edition)
                key = k;
        draftGame(key);
        if (editions.size() > 1) {
            pickOf_ = kDraftEdition;
            pickRow_ = static_cast<int>(std::find(editions.begin(), editions.end(), key) -
                                        editions.begin());
            sound("DSSWTCHN");
            return;
        }
        break;
    }
    case kDraftEdition:
        draftGame(draftEditions()[at]);
        break;
    case kDraftMaps: {
        const CatalogMaps* m = mapRows(plainOf(draft_.game))[at];
        draft_.maps = m ? m->key : "";
        draftNamed();
        break;
    }
    case kDraftMods: {
        // (On or off; the list stays.)
        const CatalogMod& mod = *modRows(plainOf(draft_.game))[at];
        const auto on = std::find(draft_.mods.begin(), draft_.mods.end(), mod.key);
        if (on == draft_.mods.end())
            draft_.mods.push_back(mod.key);
        else
            draft_.mods.erase(on);
        draftNamed();
        sound("DSSTNMOV");
        return;
    }
    case kDraftBackground:
        draft_.background = backgrounds_[at];
        break;
    case kDraftLabel: {
        const std::vector<std::string> labels = myLabels();
        if (at < labels.size()) {
            draft_.label = labels[at];
            draft_.labelled = true;
        } else {
            typeName("NEW LABEL", draft_.label, draft_.labelled, kMyLabelLength, false);
        }
        break;
    }
    default:
        break;
    }
    screen_ = Screen::MyGameEdit;
}

auto Launcher::drawMyGameEdit(const Look& look) -> void
{
    static const char* const kLabels[kDraftRows] = {"GAME", "EDITION", "MAPS",       "MODS",
                                                    "NAME", "LABEL",   "BACKGROUND", "SAVE"};
    if (screen_ == Screen::MyGamePick) {
        const std::vector<Pick> picks = myPicks();
        drawPicks(look, picks, pickRow_);
        const Pick* chosen = picks.empty() ? nullptr : &picks[static_cast<std::size_t>(pickRow_)];
        drawFooter(look, {chosen ? chosen->note : "",
                          Tone::Grey,
                          {{V_ConfirmButton(), !chosen || !chosen->can ? ""
                                               : pickOf_ == kDraftMods ? "ON/OFF"
                                                                       : "CHOOSE"},
                           {V_BackButton(), "BACK"}}});
        return;
    }
    const CatalogEntry e = draftEntry();
    const bool here = plain_.count(draft_.game) != 0;
    const CatalogMaps* maps = findMaps(draft_.maps);
    std::string mods = draft_.mods.empty() ? "NONE" : std::to_string(draft_.mods.size()) + " ON";
    if (draft_.mods.size() == 1)
        if (const CatalogMod* mod = findMod(draft_.mods.front()))
            mods = mod->title;
    const std::string values[kDraftRows] = {here ? e.title : "NOT HERE",
                                            kEditionNames[e.edition],
                                            maps ? maps->title : "DEFAULT",
                                            mods,
                                            draft_.name,
                                            draft_.label,
                                            backgroundName(draft_.background),
                                            ""};
    const int right = V_UiWidth() - 12;
    const std::vector<int> rows = draftRows();
    draftRow_ = std::clamp(draftRow_, 0, static_cast<int>(rows.size()) - 1);
    const int chosen = rows[static_cast<std::size_t>(draftRow_)];
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const int i = rows[static_cast<std::size_t>(r)];
        const int y = listTop() + r * kRowHeight;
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
                                                   "ITS MAPS: DEFAULT (THE GAME'S OWN), OR A PACK",
                                                   "THE GAMEPLAY MODS ON IT",
                                                   "AS IT IS LISTED",
                                                   "THE TAB IT IS IN: A GAME'S, OR A NEW ONE",
                                                   "ITS PICTURE BEHIND THE LAUNCHER",
                                                   "SAVES: AS ITS GAME'S WITH THESE"};
    drawFooter(look, {draftNote_.empty() ? std::string(kNotes[chosen]) : draftNote_,
                      draftNote_.empty() ? Tone::Grey : Tone::Gold,
                      {{V_ConfirmButton(), chosen == kDraftName   ? "EDIT"
                                           : chosen == kDraftSave ? "SAVE"
                                           : opensList(chosen)    ? "CHOOSE"
                                                                  : ""},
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
        screen_ = Screen::List; // (Triangle on the list opened it)
    }
    return nullptr;
}

// Screen::MyGameEdit's buttons.
auto Launcher::handleMyGameEdit(const Input& in) -> const CatalogEntry*
{
    // GAME, EDITION, MAPS, MODS and LABEL: Cross, their list (MY GAMES'
    // picks); NAME: Cross, the keyboard; SAVE: Cross, or START anywhere.
    const std::vector<int> rows = draftRows();
    draftRow_ = std::clamp(draftRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const int row = rows[static_cast<std::size_t>(draftRow_)];
    if (in.upDown)
        draftNote_.clear();
    if (in.down(in.confirm) && opensList(row)) {
        pickOf_ = row;
        if (row == kDraftBackground)
            listBackgrounds();
        const std::vector<Pick> picks = myPicks();
        const auto on =
            std::find_if(picks.begin(), picks.end(), [](const Pick& p) { return p.on; });
        pickRow_ = on == picks.end() ? 0 : static_cast<int>(on - picks.begin());
        screen_ = Screen::MyGamePick;
    } else if (row == kDraftName && in.down(in.confirm)) {
        typeName("ITS NAME", draft_.name, draft_.named, kMyNameLength);
    } else if ((row == kDraftSave && in.down(in.confirm)) || in.down(platform::PadButton::Start)) {
        saveDraft();
    } else if (in.down(in.cancel)) {
        screen_ = Screen::MyGames;
    }
    return nullptr;
}

// Screen::MyGamePick's buttons.
auto Launcher::handleMyGamePick(const Input& in) -> const CatalogEntry*
{
    const int picked = pickedFrom(in, myPicks(), pickRow_, pickOf_ == kDraftMods);
    if (picked >= 0)
        pickFor(picked);
    else if (in.down(in.cancel))
        screen_ = Screen::MyGameEdit;
    return nullptr;
}

auto Launcher::opensList(int row) const -> bool
{
    const bool here = plain_.count(draft_.game) != 0;
    switch (row) {
    case kDraftGame:
    case kDraftLabel:
    case kDraftBackground:
        return true;
    case kDraftEdition:
        return draftEditions().size() > 1;
    case kDraftMaps:
        return here && draftMapChoices().size() > 1;
    case kDraftMods:
        return here && !modRows(plainOf(draft_.game)).empty();
    default:
        return false;
    }
}

} // namespace engine::launcher
