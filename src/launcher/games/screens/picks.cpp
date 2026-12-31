// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: a list to pick from (Pick), drawn and worked the same
// wherever there is one: a game's MAPS and MODS (GAME DETAILS), MY GAMES'
// choices. What is listed for a game's packs and mods is made here once.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::drawPicks(const Look& look, const std::vector<Pick>& picks, int& at, int top) -> void
{
    if (picks.empty())
        return;
    at = std::clamp(at, 0, static_cast<int>(picks.size()) - 1);
    drawNames(
        look, static_cast<int>(picks.size()), at,
        [&](int i) {
            const Pick& p = picks[static_cast<std::size_t>(i)];
            NameRow r;
            r.title = p.name;
            r.value = p.value;
            r.tag = p.tag;
            r.valueColour = p.on ? look.gold : look.grey;
            r.greyed = !p.can;
            return r;
        },
        top);
    const Pick& chosen = picks[static_cast<std::size_t>(at)];
    std::vector<Detail> details;
    details.reserve(chosen.details.size());
    for (std::size_t i = 0; i < chosen.details.size(); ++i)
        details.push_back({chosen.details[i], i == 0 ? look.white : look.grey});
    drawChosen(look, chosen.picture, !chosen.picture.empty(), chosen.title, details, top);
}

auto Launcher::pickedFrom(const Input& in, const std::vector<Pick>& picks, int& at, bool turns)
    -> int
{
    if (picks.empty())
        return -1;
    at = std::clamp(at + in.upDown, 0, static_cast<int>(picks.size()) - 1);
    const Pick& p = picks[static_cast<std::size_t>(at)];
    if (!p.picture.empty()) {
        getMods_.worker.open();
        pollGetMods();
        wantLocalPicture(p.picture, p.files);
    }
    const bool press =
        in.down(in.confirm) ||
        (turns && (in.down(platform::PadButton::Left) || in.down(platform::PadButton::Right)));
    return press && p.can ? at : -1;
}

auto Launcher::gameFiles(const CatalogEntry& game) -> std::vector<std::string>
{
    std::vector<std::string> files{game.iwad};
    files.insert(files.end(), game.files.begin(), game.files.end());
    return files;
}

auto Launcher::mapPicks(const CatalogEntry& plain, const std::string& chosen) const
    -> std::vector<Pick>
{
    std::vector<Pick> picks;
    const std::string own = std::to_string(plain.maps.size()) + " MAPS";
    for (const CatalogMaps* m : mapRows(plain)) {
        Pick p;
        p.name = m ? m->title : "DEFAULT";
        p.on = m ? chosen == m->key : chosen.empty();
        p.value = p.on ? "ON" : "";
        p.can = !m || !m->needs;
        p.tag = m && !m->official ? "FAN" : "";
        p.picture = m ? "w" + m->key : "g" + plain.key;
        p.files = m ? m->files : gameFiles(plain);
        p.title = m ? m->title : plain.title;
        p.details = {!m            ? "THE GAME'S OWN MAPS"
                     : m->official ? "OFFICIAL ADD-ON"
                                   : "FAN-MADE LEVEL PACK",
                     m ? m->detail : own};
        p.note = !m         ? own + ", AS THE GAME HAS THEM"
                 : m->needs ? D_DescribeNeeds(m->needs)
                            : m->detail + ": THEIR OWN SAVES AND PROGRESS";
        picks.push_back(std::move(p));
    }
    return picks;
}

auto Launcher::modPicks(const CatalogEntry& plain, const std::vector<std::string>& on) const
    -> std::vector<Pick>
{
    std::vector<Pick> picks;
    for (const CatalogMod* m : modRows(plain)) {
        Pick p;
        const std::string why = whyNot(*m, plain);
        const bool turnedOn = std::find(on.begin(), on.end(), m->key) != on.end();
        p.name = m->title;
        p.can = why.empty();
        p.on = p.can && turnedOn;
        p.value = !p.can ? "-" : turnedOn ? "ON" : "OFF";
        p.picture = "w" + m->key;
        p.files = m->files;
        p.title = m->title;
        p.details = {"GAMEPLAY MOD", !p.can ? "" : turnedOn ? "ON FOR THIS GAME" : "OFF"};
        p.note = !p.can                         ? why
                 : D_ModMadeForOther(*m, plain) ? "MADE FOR DOOM II: SOME PARTS MAY NOT SHOW"
                                                : "ITS SAVES AND PROGRESS ARE KEPT APART";
        picks.push_back(std::move(p));
    }
    return picks;
}

} // namespace engine::launcher
