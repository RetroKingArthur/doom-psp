// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_diag.h"

#include "core/per_game.h"
#include "core/z_zone.h"
#include "game/g_session.h"
#include "game/m_misc.h"
#include "game/m_settings.h"
#include "platform/Platform.h"
#include "play/p_level.h"
#include "sys/i_busy.h"
#include "sys/i_system.h"
#include "ui/m_menu.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <string>
#include <vector>

namespace engine {

namespace {

// A frame of play this long or more is a hitch.
constexpr std::uint64_t kHitchMicros = 50000;
constexpr std::uint64_t kBigHitchMicros = 100000;
constexpr int kHitchLines = 8; // (a report window's, at most)

// The report window's frames.
std::uint64_t g_lastFrameAt = 0;
std::uint64_t g_worstFrame = 0;
int g_hitches = 0;
int g_bigHitches = 0;
int g_hitchLines = 0;
// What the last frame had seen, for the next one's line.
WadReadStats g_diskAtFrame;
ZonePurges g_purgesAtFrame;
int g_ticAtFrame = 0;
// What the last report had seen.
ZonePurges g_purgesLogged;

// The settings as last logged (empty: none yet; the program's, not a
// game's: settings outlive the games).
std::vector<int> g_settingsSeen;

// The settings changed since the last call: the first time, those not at
// their defaults.
void logSettings()
{
    const bool first = g_settingsSeen.empty();
    std::size_t i = 0;
    M_ForEachIntSetting([&](const char* name, int value, int fallback) {
        if (i >= g_settingsSeen.size())
            g_settingsSeen.push_back(value);
        if (first && value != fallback)
            I_Printf("settings: %s %d (default %d)\n", name, value, fallback);
        else if (!first && value != g_settingsSeen[i])
            I_Printf("settings: %s %d -> %d\n", name, g_settingsSeen[i], value);
        g_settingsSeen[i++] = value;
    });
}

// The WADS folder, a folder deep (the games and mods there), with sizes.
void logWads()
{
    platform::FileSystem& files = platform::fileSystem();
    const std::string wads = files.dataDirectory();
    for (const auto& entry : files.listWithSizes(wads)) {
        if (entry.name.back() != '/') {
            I_Printf("wads: %s %lld\n", entry.name.c_str(), static_cast<long long>(entry.size));
            continue;
        }
        for (const auto& inner : files.listWithSizes(wads + entry.name))
            I_Printf("wads: %s%s %lld\n", entry.name.c_str(), inner.name.c_str(),
                     static_cast<long long>(inner.size));
    }
}

void logState()
{
    const std::string state = platform::system().systemState();
    if (!state.empty())
        I_Printf("system: %s\n", state.c_str());
}

} // namespace

bool D_Logging()
{
    return M_Settings().debug_logging != 0;
}

void D_DiagStart()
{
    if (!D_Logging())
        return;
    for (const std::string& fact : platform::system().systemFacts())
        I_Printf("system: %s\n", fact.c_str());
    logState();
    logWads();
    logSettings();
}

// The frame's time from the last's, in play (a level shown, not loading,
// past its first tics, no menu over it: the game paused under one, frames
// are drawn only as it changes): the worst, the hitches, a line for each.
void D_DiagFrame(std::uint64_t now)
{
    const WadReadStats& disk = W_ReadStats();
    const ZonePurges& purges = Z_Purges();
    const int tic = G_Session().gametic;
    const bool play = G_Session().gamestate == GS_LEVEL && !I_BusyActive() && !M_MenuActive() &&
                      !G_Session().paused && P_LevelState().leveltime > 2 && g_lastFrameAt != 0;
    if (play) {
        const std::uint64_t took = now - g_lastFrameAt;
        g_worstFrame = std::max(g_worstFrame, took);
        if (took >= kHitchMicros) {
            ++g_hitches;
            g_bigHitches += took >= kBigHitchMicros ? 1 : 0;
            if (D_Logging() && g_hitchLines < kHitchLines) {
                ++g_hitchLines;
                I_Printf("hitch: a frame of %d ms at tic %d: %d tics run, %u lumps read (%u KiB, "
                         "%d ms), %u blocks purged (%u KiB)\n",
                         static_cast<int>(took / 1000), tic, tic - g_ticAtFrame,
                         static_cast<unsigned>(disk.reads - g_diskAtFrame.reads),
                         static_cast<unsigned>((disk.bytes - g_diskAtFrame.bytes) / 1024),
                         static_cast<int>((disk.micros - g_diskAtFrame.micros) / 1000),
                         purges.blocks - g_purgesAtFrame.blocks,
                         static_cast<unsigned>((purges.bytes - g_purgesAtFrame.bytes) / 1024));
            }
        }
    }
    g_lastFrameAt = now;
    g_diskAtFrame = disk;
    g_purgesAtFrame = purges;
    g_ticAtFrame = tic;
}

void D_DiagReport()
{
    if (D_Logging()) {
        const ZonePurges& purges = Z_Purges();
        I_Printf("perf frames: worst %d ms, %d over 50 ms, %d over 100 ms | zone %d of %d KiB "
                 "free or cached, %u blocks purged (%u KiB) since the last report\n",
                 static_cast<int>(g_worstFrame / 1000), g_hitches, g_bigHitches,
                 Z_FreeMemory() / 1024, Z_ZoneSize() / 1024, purges.blocks - g_purgesLogged.blocks,
                 static_cast<unsigned>((purges.bytes - g_purgesLogged.bytes) / 1024));
        g_purgesLogged = purges;
        logState();
        logSettings();
    }
    g_worstFrame = 0;
    g_hitches = g_bigHitches = g_hitchLines = 0;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_lastFrameAt, g_worstFrame, g_hitches, g_bigHitches, g_hitchLines, g_diskAtFrame,
         g_purgesAtFrame, g_ticAtFrame, g_purgesLogged);

} // namespace engine
