// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: GAME DETAILS' MODS: gameplay mods (game/d_mods) turned on
// or off for a game, kept in mods.txt (model/mods); and, for ONLINE, the
// games here with the mods others may host.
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

auto Launcher::applyMods(const std::string& key) -> void
{
    CatalogEntry* e = editable(key);
    if (!e)
        return;
    const CatalogEntry& plain = plainOf(key);
    std::vector<CatalogMod> on;
    for (const std::string& modKey : modChoices_.of(key))
        if (const CatalogMod* mod = findMod(modKey); mod && D_ModFits(*mod, plain))
            on.push_back(*mod);
    *e = D_WithMods(plain, std::move(on));
    fingerprints_.erase(key);
}

auto Launcher::movedKey(const std::string& key) -> std::string
{
    const CatalogMod* mod = findMod(key);
    if (!mod || mod->home.empty() || !plain_.count(mod->home))
        return key;
    if (!modChoices_.known(mod->home)) {
        modChoices_.set(mod->home, mod->key, true);
        modChoices_.save();
        I_Printf("launcher: %s is a gameplay mod now: on for %s\n", mod->title.c_str(),
                 plainOf(mod->home).title.c_str());
    }
    return mod->home;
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
    const std::vector<const CatalogMod*> rows = modRows(plainOf(e.key));
    std::string note;
    bool canChange = false;
    if (rows.empty()) {
        drawText(look, 28, kListTop, "NO GAMEPLAY MODS FOUND", look.grey);
        drawText(look, 28, kListTop + kRowHeight * 3 / 2, "A MOD THAT CHANGES WEAPONS OR MONSTERS,",
                 nullptr);
        drawText(look, 28, kListTop + kRowHeight * 5 / 2,
                 "IN A FOLDER OF ITS OWN IN WADS, IS LISTED HERE", nullptr);
    } else {
        modRow_ = std::clamp(modRow_, 0, static_cast<int>(rows.size()) - 1);
        const int visible = (kFooterTop - kListTop) / kRowHeight;
        const int top = std::clamp(modRow_ - visible + 1, 0,
                                   std::max(0, static_cast<int>(rows.size()) - visible));
        for (int i = top; i < static_cast<int>(rows.size()) && i < top + visible; ++i) {
            const CatalogMod& m = *rows[static_cast<std::size_t>(i)];
            const int y = kListTop + (i - top) * kRowHeight;
            const bool selected = i == modRow_;
            const bool fits = whyNot(m, e).empty();
            const bool on = fits && modChoices_.isOn(e.key, m.key);
            if (selected)
                drawText(look, 18, y, ">", look.white);
            const std::string value = !fits ? "-" : on ? "< ON >" : "< OFF >";
            const int valueX = SCREENWIDTH - 12 - textWidth(look, value);
            drawText(look, 28, y, fit(look, m.title, valueX - 8 - 28),
                     !fits      ? look.grey
                     : selected ? look.white
                                : nullptr);
            drawText(look, valueX, y, value,
                     !fits      ? look.grey
                     : on       ? look.gold
                     : selected ? look.white
                                : look.grey);
        }
        const CatalogMod& chosen = *rows[static_cast<std::size_t>(modRow_)];
        note = whyNot(chosen, e);
        canChange = note.empty();
        if (canChange)
            note = D_ModMadeForOther(chosen, e) ? "MADE FOR DOOM II: SOME PARTS MAY NOT SHOW"
                                                : "ITS SAVES AND PROGRESS ARE KEPT APART";
    }
    drawFooter(look, {note,
                      Tone::Grey,
                      {{V_ConfirmButton(), canChange ? "ON/OFF" : ""},
                       {V_BackButton(), "BACK"},
                       {PadGlyph::Start, e.needs ? "" : "PLAY"}}});
}

auto Launcher::handleMods(const Input& in) -> void
{
    const CatalogEntry& e = entry();
    const std::vector<const CatalogMod*> rows = modRows(plainOf(e.key));
    if (rows.empty())
        return;
    modRow_ = std::clamp(modRow_ + in.upDown, 0, static_cast<int>(rows.size()) - 1);
    const bool turn = in.down(platform::PadButton::Left) || in.down(platform::PadButton::Right) ||
                      in.down(in.confirm);
    const CatalogMod& mod = *rows[static_cast<std::size_t>(modRow_)];
    if (!turn || !whyNot(mod, e).empty())
        return;
    const std::string key = e.key;
    const bool on = !modChoices_.isOn(key, mod.key);
    modChoices_.set(key, mod.key, on);
    modChoices_.save();
    applyMods(key);
    I_Printf("launcher: %s %s for %s\n", mod.title.c_str(), on ? "on" : "off",
             plainOf(key).title.c_str());
    // (Another game, as far as what it keeps goes: its own.)
    const CatalogEntry& now = entry();
    finished_ = DR_Read(cacheName(now));
    cacheBytes_ = DC_GameBytes(cacheName(now));
    cacheLevels_ = R_KeptLevels(cacheName(now));
    sound("DSSTNMOV");
}

auto Launcher::eachVariant(const CatalogEntry& plain,
                           const std::function<void(const CatalogEntry&)>& visit) const -> void
{
    std::vector<const CatalogMod*> fitting;
    for (const CatalogMod& m : catalog_.mods)
        if (D_ModFits(m, plain))
            fitting.push_back(&m);
    visit(plain);
    for (const CatalogMod* a : fitting) {
        visit(D_WithMods(plain, {*a}));
        for (const CatalogMod* b : fitting)
            if (b != a)
                visit(D_WithMods(plain, {*a, *b}));
    }
}

auto Launcher::variantFor(std::uint32_t fingerprint) -> const CatalogEntry*
{
    if (!variantsKnown_) {
        for (const auto& game : plain_) {
            if (game.second.needs)
                continue;
            eachVariant(game.second, [&](const CatalogEntry& v) {
                Variant variant{game.first, {}};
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
        made = joinable_.emplace(fingerprint, D_WithMods(plainOf(found->second.game), mods)).first;
    }
    return &made->second;
}

} // namespace engine::launcher
