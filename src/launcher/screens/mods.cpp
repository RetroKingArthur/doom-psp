// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: GAME DETAILS' MAPS and MODS: a level pack chosen and
// gameplay mods turned on or off for a game (game/d_mods), kept in mods.txt
// (model/mods); and, for ONLINE, the games here with the packs and mods
// others may host.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::plainOf(const std::string& key) const -> const CatalogEntry&
{
    return plain_.at(key);
}

auto Launcher::editable(const std::string& key) -> CatalogEntry*
{
    for (CatalogGroup& g : catalog_.groups)
        for (CatalogEntry& e : g.entries)
            if (e.key == key)
                return &e;
    return nullptr;
}

auto Launcher::findMod(const std::string& key) const -> const CatalogMod*
{
    for (const CatalogMod& m : catalog_.mods)
        if (m.key == key)
            return &m;
    return nullptr;
}

auto Launcher::findMaps(const std::string& key) const -> const CatalogMaps*
{
    for (const CatalogMaps& m : catalog_.maps)
        if (m.key == key)
            return &m;
    return nullptr;
}

auto Launcher::applyChoices(const std::string& key) -> void
{
    CatalogEntry* e = editable(key);
    if (!e)
        return;
    // (A player's game: its game's, as that game with them would be: the
    // same saves.)
    const MyGame* mine = myGames_.find(key);
    const CatalogEntry& plain = plainOf(mine ? mine->game : key);
    const CatalogMaps* maps = findMaps(modChoices_.maps(key));
    if (maps && !D_MapsFit(*maps, plain))
        maps = nullptr;
    std::vector<CatalogMod> on;
    for (const std::string& modKey : modChoices_.of(key))
        if (const CatalogMod* mod = findMod(modKey); mod && D_ModFits(*mod, plain))
            on.push_back(*mod);
    *e = D_GameWith(plain, maps, std::move(on));
    if (mine)
        asMine(*e, *mine);
    fingerprints_.erase(key);
}

auto Launcher::movedKey(const std::string& key) -> std::string
{
    const CatalogMod* mod = findMod(key);
    const CatalogMaps* maps = findMaps(key);
    const std::string home = mod ? mod->home : maps ? maps->home : "";
    if (home.empty() || !plain_.count(home))
        return key;
    if (!modChoices_.known(home)) {
        if (mod)
            modChoices_.set(home, mod->key, true);
        else
            modChoices_.setMaps(home, maps->key);
        modChoices_.save();
        I_Printf("launcher: %s is chosen in %s's %s now\n",
                 (mod ? mod->title : maps->title).c_str(), plainOf(home).title.c_str(),
                 mod ? "MODS" : "MAPS");
    }
    return home;
}

auto Launcher::mapRows(const CatalogEntry& game) const -> std::vector<const CatalogMaps*>
{
    std::vector<const CatalogMaps*> rows{nullptr};
    for (const CatalogMaps& m : catalog_.maps) {
        // (Made for its kind of game; one it cannot play greyed.)
        CatalogMaps fit = m;
        fit.needs = 0;
        if (D_MapsFit(fit, game))
            rows.push_back(&m);
    }
    return rows;
}

auto Launcher::refreshDetails() -> void
{
    const CatalogEntry& now = entry();
    finished_ = DR_Read(cacheName(now));
    cacheBytes_ = DC_GameBytes(cacheName(now));
    cacheLevels_ = R_KeptLevels(cacheName(now));
}

auto Launcher::drawMaps(const Look& look, const CatalogEntry& e) -> void
{
    const CatalogEntry& plain = plainOf(e.key);
    const std::vector<const CatalogMaps*> rows = mapRows(plain);
    std::string note;
    bool canChoose = false;
    if (rows.size() == 1) {
        drawText(look, 28, kListTop,
                 plain.takesMaps ? "NO LEVEL PACKS FOR THIS GAME"
                                 : "THIS GAME'S LEVELS ARE ITS OWN",
                 look.grey);
        drawText(look, 28, kListTop + kRowHeight * 3 / 2, "A LEVEL PACK GOES ON THE GAMES THAT",
                 nullptr);
        drawText(look, 28, kListTop + kRowHeight * 5 / 2, "HAVE ALL THE TEXTURES ITS MAPS USE",
                 nullptr);
    } else {
        mapRow_ = std::clamp(mapRow_, 0, static_cast<int>(rows.size()) - 1);
        drawNames(look, static_cast<int>(rows.size()), mapRow_, [&](int i) {
            const CatalogMaps* m = rows[static_cast<std::size_t>(i)];
            NameRow r;
            r.title = m ? m->title : "ITS OWN LEVELS";
            r.greyed = m && m->needs;
            r.value = (m ? e.levelPack.key == m->key : e.levelPack.key.empty()) ? "ON" : "";
            r.valueColour = look.gold;
            return r;
        });
        const CatalogMaps* m = rows[static_cast<std::size_t>(mapRow_)];
        drawChosen(look, m ? "w" + m->key : "g" + plain.key, true, m ? m->title : plain.title,
                   {{m ? "LEVEL PACK" : "ITS OWN LEVELS", look.white},
                    {m ? m->detail : std::to_string(plain.maps.size()) + " MAPS", look.grey}});
        canChoose = !m || !m->needs;
        note = !m         ? std::to_string(plain.maps.size()) + " MAPS, AS THE GAME HAS THEM"
               : m->needs ? D_DescribeNeeds(m->needs)
                          : m->detail + ": THEIR OWN SAVES AND PROGRESS";
    }
    drawFooter(look, {note,
                      Tone::Grey,
                      {{V_ConfirmButton(), canChoose ? "CHOOSE" : ""},
                       {V_BackButton(), "BACK"},
                       {PadGlyph::Start, e.needs ? "" : "PLAY"}}});
}

// A game's own files, as it loads them.
static std::vector<std::string> gameFiles(const CatalogEntry& game)
{
    std::vector<std::string> files{game.iwad};
    files.insert(files.end(), game.files.begin(), game.files.end());
    return files;
}

auto Launcher::handleMaps(const Input& in) -> void
{
    const std::string key = entry().key;
    const std::vector<const CatalogMaps*> rows = mapRows(plainOf(key));
    mapRow_ = std::clamp(mapRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const CatalogMaps* m = rows[static_cast<std::size_t>(mapRow_)];
    if (rows.size() > 1) {
        getMods_.worker.open();
        pollGetMods();
        wantLocalPicture(m ? "w" + m->key : "g" + key, m ? m->files : gameFiles(plainOf(key)));
    }
    if (!in.down(in.confirm) || (m && m->needs) || rows.size() == 1)
        return;
    modChoices_.setMaps(key, m ? m->key : "");
    modChoices_.save();
    applyChoices(key);
    I_Printf("launcher: %s for %s\n", m ? m->title.c_str() : "its own levels",
             plainOf(key).title.c_str());
    refreshDetails();
    sound("DSSTNMOV");
}

auto Launcher::whyNot(const CatalogMod& mod, const CatalogEntry& game) -> std::string
{
    if (mod.needs)
        return D_DescribeNeeds(mod.needs);
    if (game.needs)
        return "THIS GAME CANNOT START: " + D_DescribeNeeds(game.needs);
    if (game.mode == shareware)
        return "NOT ON THE SHAREWARE GAME";
    if (!D_ModFits(mod, game))
        return mod.fits == ModFits::Doom2 ? "MADE FOR DOOM II'S GAMES" : "MADE FOR DOOM'S GAMES";
    return "";
}

auto Launcher::modRows(const CatalogEntry& game) const -> std::vector<const CatalogMod*>
{
    std::vector<const CatalogMod*> rows;
    for (const CatalogMod& m : catalog_.mods)
        if (whyNot(m, game).empty())
            rows.push_back(&m);
    for (const CatalogMod& m : catalog_.mods)
        if (!whyNot(m, game).empty())
            rows.push_back(&m);
    return rows;
}

auto Launcher::drawMods(const Look& look, const CatalogEntry& e) -> void
{
    drawModList(look, plainOf(e.key), modChoices_.of(e.key),
                {PadGlyph::Start, e.needs ? "" : "PLAY"});
}

auto Launcher::drawModList(const Look& look, const CatalogEntry& plain,
                           const std::vector<std::string>& on, const Hint& start) -> void
{
    const std::vector<const CatalogMod*> rows = modRows(plain);
    const auto isOn = [&on](const CatalogMod& m) {
        return std::find(on.begin(), on.end(), m.key) != on.end();
    };
    std::string note;
    bool canChange = false;
    if (rows.empty()) {
        drawText(look, 28, kListTop, "NO GAMEPLAY MODS FOUND", look.grey);
        drawText(look, 28, kListTop + kRowHeight * 3 / 2,
                 "A MOD CHANGES WEAPONS OR MONSTERS:", nullptr);
        drawText(look, 28, kListTop + kRowHeight * 5 / 2, "IN A FOLDER IN WADS, IT IS LISTED HERE",
                 nullptr);
        drawText(look, 28, kListTop + kRowHeight * 4,
                 "NEW LEVELS ARE IN MAPS. FOR MORE OF BOTH:", nullptr);
        drawText(look, 28, kListTop + kRowHeight * 5, "OPTIONS, GET MODS", nullptr);
    } else {
        modRow_ = std::clamp(modRow_, 0, static_cast<int>(rows.size()) - 1);
        drawNames(look, static_cast<int>(rows.size()), modRow_, [&](int i) {
            const CatalogMod& m = *rows[static_cast<std::size_t>(i)];
            const bool turnedOn = isOn(m);
            NameRow r;
            r.title = m.title;
            r.greyed = !whyNot(m, plain).empty();
            r.value = r.greyed ? "-" : turnedOn ? "ON" : "OFF";
            r.valueColour = !r.greyed && turnedOn ? look.gold : look.grey;
            return r;
        });
        const CatalogMod& chosen = *rows[static_cast<std::size_t>(modRow_)];
        note = whyNot(chosen, plain);
        drawChosen(look, "w" + chosen.key, true, chosen.title,
                   {{"GAMEPLAY MOD", look.white},
                    {!note.empty()  ? ""
                     : isOn(chosen) ? "ON FOR THIS GAME"
                                    : "OFF",
                     look.grey}});
        canChange = note.empty();
        if (canChange)
            note = D_ModMadeForOther(chosen, plain) ? "MADE FOR DOOM II: SOME PARTS MAY NOT SHOW"
                                                    : "ITS SAVES AND PROGRESS ARE KEPT APART";
    }
    drawFooter(look,
               {note,
                Tone::Grey,
                {{V_ConfirmButton(), canChange ? "ON/OFF" : ""}, {V_BackButton(), "BACK"}, start}});
}

auto Launcher::modTurned(const Input& in, const CatalogEntry& plain) -> const CatalogMod*
{
    const std::vector<const CatalogMod*> rows = modRows(plain);
    if (rows.empty())
        return nullptr;
    modRow_ = std::clamp(modRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const bool turn = in.down(platform::PadButton::Left) || in.down(platform::PadButton::Right) ||
                      in.down(in.confirm);
    const CatalogMod& mod = *rows[static_cast<std::size_t>(modRow_)];
    getMods_.worker.open();
    pollGetMods();
    wantLocalPicture("w" + mod.key, mod.files);
    return turn && whyNot(mod, plain).empty() ? &mod : nullptr;
}

auto Launcher::handleMods(const Input& in) -> void
{
    const std::string key = entry().key;
    const CatalogMod* mod = modTurned(in, plainOf(key));
    if (!mod)
        return;
    const bool on = !modChoices_.isOn(key, mod->key);
    modChoices_.set(key, mod->key, on);
    modChoices_.save();
    applyChoices(key);
    I_Printf("launcher: %s %s for %s\n", mod->title.c_str(), on ? "on" : "off",
             plainOf(key).title.c_str());
    refreshDetails();
    sound("DSSTNMOV");
}

auto Launcher::eachVariant(const CatalogEntry& plain,
                           const std::function<void(const CatalogEntry&)>& visit) const -> void
{
    std::vector<const CatalogMod*> fitting;
    for (const CatalogMod& m : catalog_.mods)
        if (D_ModFits(m, plain))
            fitting.push_back(&m);
    std::vector<const CatalogMaps*> packs{nullptr};
    for (const CatalogMaps& m : catalog_.maps)
        if (D_MapsFit(m, plain))
            packs.push_back(&m);
    for (const CatalogMaps* maps : packs) {
        visit(D_GameWith(plain, maps, {}));
        for (const CatalogMod* a : fitting) {
            visit(D_GameWith(plain, maps, {*a}));
            for (const CatalogMod* b : fitting)
                if (b != a)
                    visit(D_GameWith(plain, maps, {*a, *b}));
        }
    }
}

auto Launcher::variantFor(std::uint32_t fingerprint) -> const CatalogEntry*
{
    if (!variantsKnown_) {
        for (const auto& game : plain_) {
            if (game.second.needs || game.second.named)
                continue;
            eachVariant(game.second, [&](const CatalogEntry& v) {
                Variant variant{game.first, v.levelPack.key, {}};
                for (const CatalogMod& m : v.mods)
                    variant.mods.push_back(m.key);
                variants_.emplace(D_EntryFingerprint(v), std::move(variant));
            });
        }
        variantsKnown_ = true;
    }
    const auto found = variants_.find(fingerprint);
    if (found == variants_.end())
        return nullptr;
    auto made = joinable_.find(fingerprint);
    if (made == joinable_.end()) {
        std::vector<CatalogMod> mods;
        for (const std::string& key : found->second.mods)
            if (const CatalogMod* mod = findMod(key))
                mods.push_back(*mod);
        made = joinable_
                   .emplace(fingerprint, D_GameWith(plainOf(found->second.game),
                                                    findMaps(found->second.maps), mods))
                   .first;
    }
    return &made->second;
}

} // namespace engine::launcher
