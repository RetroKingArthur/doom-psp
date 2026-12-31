// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: GAME DETAILS: DEMOS, the game's own demos (game/d_demos:
// recorded in it, OPTIONS: GAME: RECORD DEMO), played back with Cross,
// deleted with Square pressed twice.
//
#include "launcher/launcher_class.h"

#include <cstdio>

namespace engine::launcher {

auto Launcher::demoPicks(const CatalogEntry& e) const -> std::vector<Pick>
{
    static const char* const kShort[] = {"ITYTD", "HNTR", "HMP", "UV", "NM"};
    std::vector<Pick> picks;
    for (std::size_t i = 0; i < demos_.size(); ++i) {
        const DemoFile& demo = demos_[i];
        Pick p;
        p.name = demo.name;
        p.title = demo.name;
        if (demo.map > 0) {
            char where[16];
            if (e.mode == commercial)
                std::snprintf(where, sizeof where, "MAP%02d", demo.map);
            else
                std::snprintf(where, sizeof where, "E%dM%d", demo.episode, demo.map);
            const int skill = std::clamp(demo.skill, 1, 5) - 1;
            p.value = std::string(where) + " " + kShort[skill];
            char length[32];
            std::snprintf(length, sizeof length, "%d:%02d LONG", demo.tics / 35 / 60,
                          demo.tics / 35 % 60);
            p.details = {std::string(where) + ", " + kSkillNames[skill], length,
                         "FROM THE LEVEL'S START"};
        } else {
            p.value = "?";
            p.details = {"NOT A DEMO THIS GAME RECORDED"};
        }
        p.note = static_cast<int>(i) == demoDeleteArmed_ ? "SQUARE AGAIN DELETES IT"
                                                         : "PLAYED WITH THIS GAME'S MODS AS NOW";
        picks.push_back(p);
    }
    return picks;
}

auto Launcher::drawDemos(const Look& look, const CatalogEntry& e) -> void
{
    const std::vector<Pick> picks = demoPicks(e);
    std::string note;
    if (picks.empty()) {
        drawText(look, 28, titledTop(), "NO DEMOS YET", look.grey);
        drawText(look, 28, titledTop() + kRowHeight * 3 / 2, "RECORD ONE IN THE GAME: OPTIONS,",
                 nullptr);
        drawText(look, 28, titledTop() + kRowHeight * 5 / 2, "GAME, RECORD DEMO", nullptr);
    } else {
        drawPicks(look, picks, demoRow_, titledTop());
        note = picks[static_cast<std::size_t>(demoRow_)].note;
    }
    const bool any = !picks.empty() && !e.needs;
    drawFooter(look, {note,
                      demoDeleteArmed_ >= 0 ? Tone::Gold : Tone::Grey,
                      {{V_ConfirmButton(), any ? "PLAY" : ""},
                       {PadGlyph::Square, picks.empty() ? "" : "DELETE"},
                       {V_BackButton(), "BACK"}}});
}

auto Launcher::handleDemos(const Input& in) -> const CatalogEntry*
{
    const CatalogEntry& e = entry();
    const std::vector<Pick> picks = demoPicks(e);
    const int was = demoRow_;
    const int picked = pickedFrom(in, picks, demoRow_);
    if (demoRow_ != was)
        demoDeleteArmed_ = -1;
    if (picks.empty())
        return nullptr;
    if (in.down(platform::PadButton::West)) {
        if (demoDeleteArmed_ != demoRow_) {
            demoDeleteArmed_ = demoRow_;
            sound("DSSWTCHN");
            return nullptr;
        }
        const DemoFile& demo = demos_[static_cast<std::size_t>(demoRow_)];
        const bool gone = platform::fileSystem().remove(demo.path);
        I_Printf("launcher: demo %s %s\n", demo.path.c_str(), gone ? "deleted" : "not deleted");
        demoDeleteArmed_ = -1;
        demos_ = DD_List(cacheName(e));
        demoRow_ = std::min(demoRow_, std::max(0, static_cast<int>(demos_.size()) - 1));
        sound("DSPISTOL");
        return nullptr;
    }
    if (picked < 0 || e.needs)
        return nullptr;
    // Played back (-playdemo, its path without .LMP), then the launcher again.
    std::string path = demos_[static_cast<std::size_t>(picked)].path;
    path = path.substr(0, path.size() - 4);
    netArgs_ = {"-playdemo", path, "-tolauncher"};
    I_Printf("launcher: playing demo %s\n", path.c_str());
    showStarting(e);
    return &e;
}

} // namespace engine::launcher
