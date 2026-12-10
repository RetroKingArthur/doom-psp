// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: CACHE: its size, its limit, every game's, preparing them.
//
#include "launcher/launcher_class.h"

namespace engine::launcher {

auto Launcher::cacheName(const CatalogEntry& e) -> std::string
{
    return e.saveId.empty() ? e.title : e.saveId;
}

auto Launcher::prepare(const CatalogEntry* chosen) -> const CatalogEntry&
{
    netArgs_ = {"-precache"};
    I_Printf("launcher: preparing the cache of %s\n", chosen->title.c_str());
    I_FlushLog(); // (on the Memory Stick before the game starts: if it stops, seen)
    sound("DSPISTOL");
    preparing_ = true;
    draw(chosen);
    platform::video().present(screens[0]);
    AT_Frame();
    return *chosen;
}

auto Launcher::turnCacheLimit(int turn) -> void
{
    static constexpr int kLimits[] = {64, 128, 256, 512, 1024, 2048, 0};
    constexpr int count = static_cast<int>(std::size(kLimits));
    int at = 0;
    while (at < count && kLimits[at] != M_Settings().cache_limit_mb)
        ++at;
    at = at == count ? 2 : (at + turn + count) % count;
    M_EditSettings().cache_limit_mb = kLimits[at];
}

auto Launcher::megabytes(std::int64_t bytes) -> std::string
{
    char text[24];
    std::snprintf(text, sizeof text, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return text;
}

auto Launcher::drawCache(const Look& look) -> void
{
    const std::string heading = "CACHE";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    const int right = SCREENWIDTH - 12;
    int y = kListTop;
    drawText(look, 28, y, "IN USE", nullptr);
    const std::string used = megabytes(cacheBytes_);
    drawText(look, right - textWidth(look, used), y, used, look.white);
    y += kRowHeight * 3 / 2;
    const int limit = M_Settings().cache_limit_mb;
    const std::string rows[kCacheRows][2] = {
        {"LIMIT", "< " + (limit > 0 ? std::to_string(limit) + " MB" : std::string("NONE")) + " >"},
        {"CACHE ALL GAMES", ""},
    };
    for (int i = 0; i < kCacheRows; ++i) {
        const bool selected = i == cacheRow_;
        if (selected)
            drawText(look, 18, y, ">", look.white);
        drawText(look, 28, y, rows[i][0], selected ? look.white : nullptr);
        drawText(look, right - textWidth(look, rows[i][1]), y, rows[i][1],
                 selected ? look.white : look.grey);
        y += kRowHeight;
    }
    static const char* const kNotes[kCacheRows] = {
        "THE MOST IT TAKES (THE OLDEST LET GO)",
        "EVERY GAME'S LEVELS, ONE AFTER ANOTHER",
    };
    const std::string note = preparing_ ? "STARTING TO MAKE THE CACHE..." : kNotes[cacheRow_];
    drawFooter(look, {note,
                      preparing_ ? Tone::Gold : Tone::Grey,
                      {{PadGlyph::LeftRight, cacheRow_ == kCacheLimit ? "CHANGE" : ""},
                       {V_ConfirmButton(), cacheRow_ == kCachePrepareAll ? "START" : ""},
                       {V_BackButton(), "BACK"}}});
}

} // namespace engine::launcher
