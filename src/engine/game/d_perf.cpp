// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_perf.h"
#include "core/per_game.h"

#include "platform/Platform.h"
#include "core/m_argv.h"
#include "sys/i_sound.h"
#include "sys/i_system.h"
#include "sys/i_video.h"
#include "game/m_settings.h"
#include "game/m_misc.h"
#include "game/g_session.h"
#include "core/z_zone.h"
#include "play/p_level.h"
#include "sys/i_busy.h"
#include "ui/m_menu.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cstdio>
#include <iterator>


namespace engine {

namespace {

constexpr int kSections = static_cast<int>(PerfSection::Count);
constexpr std::uint64_t kSecond = 1000000;
constexpr int kLogEverySeconds = 5;

std::uint64_t g_sectionMicros[kSections] = {};
std::uint64_t g_gpuMicros = 0;
int g_frames = 0;
int g_tics = 0;
// Sight checks since the last log line, and the tics they span.
std::uint64_t g_sightMicros = 0;
std::uint32_t g_sightChecks = 0;
std::uint32_t g_sightTraced = 0;
std::uint32_t g_sightRemembered = 0; // (settled by a wall remembered: not traced)
int g_sightTics = 0;
// The game tic's parts since the last log line.
constexpr int kGameParts = static_cast<int>(PerfGamePart::Count);
std::uint64_t g_partMicros[kGameParts] = {};
std::uint64_t g_partCount[kGameParts] = {};
std::uint64_t g_windowStart = 0;
int g_secondsSinceLog = 0;
std::uint32_t g_audioBusyAtStart = 0;
std::uint64_t g_displayMicros = 0;

PerfReport g_report;

// LOGGING's frames: a frame of play this much or more is a hitch.
constexpr std::uint64_t kHitchMicros = 50000;
constexpr std::uint64_t kBigHitchMicros = 100000;
constexpr int kHitchLines = 8; // (a report window's, at most)
std::uint64_t g_lastFrameAt = 0;
std::uint64_t g_worstFrame = 0;
int g_hitches = 0;
int g_bigHitches = 0;
int g_hitchLines = 0;
WadReadStats g_diskAtFrame;
ZonePurges g_purgesAtFrame;
ZonePurges g_purgesLogged;
int g_ticAtFrame = 0;

bool logging()
{
    return M_Settings().debug_logging != 0;
}

// Each frame's time from the last's, in play (a level shown, not loading,
// past its first tics, no menu over it: the game paused under one, frames
// are drawn as it changes): the worst, the hitches, and a line for each.
void frameTime(std::uint64_t t)
{
    const WadReadStats& disk = W_ReadStats();
    const ZonePurges& purges = Z_Purges();
    const int tic = G_Session().gametic;
    const bool play = G_Session().gamestate == GS_LEVEL && !I_BusyActive() && !M_MenuActive() &&
                      !G_Session().paused && P_LevelState().leveltime > 2 && g_lastFrameAt != 0;
    if (play) {
        const std::uint64_t took = t - g_lastFrameAt;
        g_worstFrame = std::max(g_worstFrame, took);
        if (took >= kHitchMicros) {
            ++g_hitches;
            g_bigHitches += took >= kBigHitchMicros ? 1 : 0;
            if (logging() && g_hitchLines < kHitchLines) {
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
    g_lastFrameAt = t;
    g_diskAtFrame = disk;
    g_purgesAtFrame = purges;
    g_ticAtFrame = tic;
}

void logSettingsChanged()
{
    for (const std::string& change : M_SettingsChanges())
        I_Printf("settings: %s\n", change.c_str());
}

std::uint64_t now()
{
    return platform::system().microseconds();
}

} // namespace

PerfScope::PerfScope(PerfSection section) : section_(section), start_(now()) {}

PerfScope::~PerfScope()
{
    g_sectionMicros[static_cast<int>(section_)] += now() - start_;
}

bool PERF_Measuring()
{
    return M_ShowFps() || logging();
}

void PERF_LogSystem()
{
    if (!logging())
        return;
    for (const std::string& fact : platform::system().systemFacts())
        I_Printf("system: %s\n", fact.c_str());
    const std::string state = platform::system().systemState();
    if (!state.empty())
        I_Printf("system: %s\n", state.c_str());
    // The WADS folder, a folder deep (the games and mods there), with sizes.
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
    logSettingsChanged();
}

void PERF_AddSight(std::uint32_t micros, bool traced, bool remembered)
{
    g_sightMicros += micros;
    ++g_sightChecks;
    g_sightTraced += traced ? 1 : 0;
    g_sightRemembered += remembered ? 1 : 0;
}

void PERF_AddGamePart(PerfGamePart part, std::uint32_t micros, int count)
{
    g_partMicros[static_cast<int>(part)] += micros;
    g_partCount[static_cast<int>(part)] += static_cast<std::uint64_t>(count);
}

void PERF_Tic()
{
    ++g_tics;
}

void PERF_AddDisplayMicros(std::uint64_t micros)
{
    g_displayMicros += micros;
}

namespace {
WadReadStats g_diskLogged; // at the last report
HwFrameStats g_hwTotal;
int g_hwFrames = 0;
} // namespace

void PERF_AddHwFrame(const HwFrameStats& frame)
{
    g_hwTotal.setupMicros += frame.setupMicros;
    g_hwTotal.walkMicros += frame.walkMicros;
    g_hwTotal.spritesMicros += frame.spritesMicros;
    g_hwTotal.submitMicros += frame.submitMicros;
    g_hwTotal.subsectors += frame.subsectors;
    g_hwTotal.polygons += frame.polygons;
    g_hwTotal.dropped += frame.dropped;
    g_hwTotal.clipped += frame.clipped;
    g_hwTotal.vertices += frame.vertices;
    g_hwTotal.testMicros += frame.testMicros;
    g_hwTotal.clipMicros += frame.clipMicros;
    g_hwTotal.emitMicros += frame.emitMicros;
    g_hwTotal.sendMicros += frame.sendMicros;
    g_hwTotal.batches += frame.batches;
    for (int i = 0; i < 6; ++i)
        g_hwTotal.walkPartMicros[i] += frame.walkPartMicros[i];
    g_hwTotal.walkSwitches += frame.walkSwitches;
    g_hwTotal.vramHits += frame.vramHits;
    g_hwTotal.vramCopies += frame.vramCopies;
    g_hwTotal.vramMisses += frame.vramMisses;
    g_hwTotal.vramCopiedBytes += frame.vramCopiedBytes;
    g_hwTotal.vramHeldBytes = frame.vramHeldBytes; // (the last frame's)
    ++g_hwFrames;
}

// HW TEST SAMPLE: each part's share of the time since the last report.
static void reportSamples()
{
    static constexpr const char* kNames[] = {
        "other",       "game",      "sight",      "monsters",   "things",  "sectors",
        "specials",    "setup",     "tree",       "rooms",      "floors",  "walls",
        "sprites",     "sky",       "test",       "clip",       "emit",    "send",
        "2d",          "present",   "weapon",     "statusbar",  "minimap", "hud",
        "net",         "sound",     "tic",        "interp",     "input",   "wallprep",
        "walllight",   "wallbuild", "floorlight", "floorbuild", "fog",     "roombounds",
        "treebox",     "wallangle", "wallspan",   "floorsetup", "roomz",   "wallpoints",
        "wallsectors", "wallimage", "mapnear",    "maplines",  "mapdim",     "spriteclip",
        "spritedraw",  "maskedwalls"};
    static_assert(std::size(kNames) == static_cast<std::size_t>(platform::Phase::Count));
    constexpr int kCount = static_cast<int>(platform::Phase::Count);
    std::uint32_t counts[kCount];
    std::uint32_t total = 0;
    for (int i = 0; i < kCount; ++i) {
        counts[i] = platform::profileSamples[i];
        platform::profileSamples[i] = 0;
        total += counts[i];
    }
    if (total == 0)
        return;
    int order[kCount];
    for (int i = 0; i < kCount; ++i)
        order[i] = i;
    std::sort(order, order + kCount, [&counts](int a, int b) { return counts[a] > counts[b]; });
    char line[512];
    int n = std::snprintf(line, sizeof(line), "perf sample (%u):", static_cast<unsigned>(total));
    for (int i = 0; i < kCount && counts[order[i]] > 0 && n < static_cast<int>(sizeof(line)) - 24;
         ++i)
        n += std::snprintf(line + n, sizeof(line) - static_cast<std::size_t>(n), " %s %.1f%%",
                           kNames[order[i]], 100.0 * counts[order[i]] / total);
    I_Printf("%s\n", line);
}

// HW TEST COUNTERS: the CPU's counters since the last report, per frame.
// (The first report starts them: its numbers are nothing yet.)
static void reportCounters(int frames)
{
    if (M_HwTest() != 11)
        return;
    platform::System::CpuCounters c{};
    static bool started = false;
    if (!platform::system().counters(c)) {
        I_Printf("perf counters: none on this system\n");
        return;
    }
    if (!started || frames <= 0 || c.cycles == 0) {
        started = true;
        return;
    }
    const double f = frames;
    const double k = 1000.0 * f;
    I_Printf("perf counters (%d frames): %.2f Mcycles/frame, memory stall %.1f%% | per frame: "
             "dcache misses %.1fk, writebacks %.1fk, icache misses %.1fk | loads %.0fk, stores "
             "%.0fk cached, %.1fk, %.1fk uncached | fpu %.0fk, vfpu %.1fk, bus %.0fk\n",
             frames, c.cycles / f / 1e6, 100.0 * c.memoryStall / c.cycles, c.dcacheMisses / k,
             c.dcacheWritebacks / k, c.icacheMisses / k, c.cachedLoads / k, c.cachedStores / k,
             c.uncachedLoads / k, c.uncachedStores / k, c.fpu / k, c.vfpu / k, c.busAccesses / k);
}

void PERF_FrameDone()
{
    // (HW TEST SAMPLE: 10.)
    platform::system().sample(M_HwTest() == 10);
    const platform::Video::PresentStats stats = platform::video().lastPresentStats();
    g_gpuMicros += stats.gpuWaitMicros;
    ++g_frames;

    const std::uint64_t t = now();
    frameTime(t);
    const std::uint32_t audioBusy = platform::audio().busyMicros();
    if (g_windowStart == 0) {
        g_windowStart = t;
        g_audioBusyAtStart = audioBusy;
        return;
    }
    const std::uint64_t elapsed = t - g_windowStart;
    if (elapsed < kSecond)
        return;

    const auto frames = static_cast<float>(g_frames);
    PerfReport r;
    // Rounded: the window closes at the first frame past a second, so it
    // always runs a little long, and truncating showed a steady 35 as 34.
    r.framesPerSecond = static_cast<int>((g_frames * kSecond + elapsed / 2) / elapsed);
    r.ticsPerSecond = static_cast<int>((g_tics * kSecond + elapsed / 2) / elapsed);
    const int view = static_cast<int>(PerfSection::View);
    const int present = static_cast<int>(PerfSection::Present);
    const std::uint64_t measured = g_sectionMicros[view] + g_sectionMicros[present];
    g_sectionMicros[static_cast<int>(PerfSection::Draw2D)] =
        g_displayMicros > measured ? g_displayMicros - measured : 0;
    for (int i = 0; i < kSections; ++i)
        r.msPerFrame[i] = static_cast<float>(g_sectionMicros[i]) / 1000.0f / frames;
    const int game = static_cast<int>(PerfSection::Game);
    r.msPerTic = g_tics ? static_cast<float>(g_sectionMicros[game]) / 1000.0f / g_tics : 0;
    r.gpuWaitMs = static_cast<float>(g_gpuMicros) / 1000.0f / frames;
    const std::uint32_t audioMicros = audioBusy - g_audioBusyAtStart; // wraps safely
    r.audioPercent = static_cast<int>(std::uint64_t{audioMicros} * 100 / elapsed);
    g_audioBusyAtStart = audioBusy;
    r.audioOnCoprocessor = platform::audio().usesCoprocessor();
    g_report = r;

    for (std::uint64_t& s : g_sectionMicros)
        s = 0;
    g_gpuMicros = g_displayMicros = 0;
    g_sightTics += g_tics;
    g_frames = g_tics = 0;
    g_windowStart = t;

    if ((M_ShowFps() || logging()) && ++g_secondsSinceLog >= kLogEverySeconds) {
        g_secondsSinceLog = 0;
        // Disk reads (lumps loaded or reloaded) since the last report:
        // during play each one holds the game up.
        const WadReadStats& disk = W_ReadStats();
        if (disk.reads != g_diskLogged.reads)
            I_Printf("perf disk: %u lump reads, %u KiB, %.1f ms since the last report\n",
                     static_cast<unsigned>(disk.reads - g_diskLogged.reads),
                     static_cast<unsigned>((disk.bytes - g_diskLogged.bytes) / 1024),
                     static_cast<float>(disk.micros - g_diskLogged.micros) / 1000.0f);
        g_diskLogged = disk;
        // -audioab: each window in turn with the audio rendering and idle
        // (silent: the Media Engine takes commands only), named in the log;
        // standing still, the two kinds of window compare the same frames.
        static const bool abTest = M_CheckParm("-audioab") != 0;
        static bool abIdle = false;
        if (abTest)
            I_Printf("perf audio a/b: the window before, audio %s\n",
                     abIdle ? "IDLE (silent)" : "RENDERING");
        I_Printf("perf: %d fps, %d tics/s | game %.1f ms/tic | view %.1f, 2d %.1f, "
                 "show %.1f (gpu %.1f) ms/frame | audio %d%%%s, music %s\n",
                 r.framesPerSecond, r.ticsPerSecond, r.msPerTic,
                 r.msPerFrame[static_cast<int>(PerfSection::View)],
                 r.msPerFrame[static_cast<int>(PerfSection::Draw2D)],
                 r.msPerFrame[static_cast<int>(PerfSection::Present)], r.gpuWaitMs, r.audioPercent,
                 r.audioOnCoprocessor ? " (on the Media Engine)" : "",
                 I_MusicPlaying() ? "playing" : "not playing");
        if (logging()) {
            const ZonePurges& purges = Z_Purges();
            I_Printf("perf frames: worst %d ms, %d over 50 ms, %d over 100 ms | zone %d of %d KiB "
                     "free or cached, %u blocks purged (%u KiB) since the last report\n",
                     static_cast<int>(g_worstFrame / 1000), g_hitches, g_bigHitches,
                     Z_FreeMemory() / 1024, Z_ZoneSize() / 1024,
                     purges.blocks - g_purgesLogged.blocks,
                     static_cast<unsigned>((purges.bytes - g_purgesLogged.bytes) / 1024));
            g_purgesLogged = purges;
            I_Printf("system: %s\n", platform::system().systemState().c_str());
            logSettingsChanged();
        }
        g_worstFrame = 0;
        g_hitches = g_bigHitches = g_hitchLines = 0;
        if (abTest) {
            abIdle = !abIdle;
            I_SetAudioIdle(abIdle);
        }
        if (g_sightTics > 0)
            I_Printf("perf sight: %.1f checks a tic (%.1f traced, %.1f by a wall remembered, the "
                     "rest settled by REJECT), %.2f ms/tic\n",
                     static_cast<float>(g_sightChecks) / static_cast<float>(g_sightTics),
                     static_cast<float>(g_sightTraced) / static_cast<float>(g_sightTics),
                     static_cast<float>(g_sightRemembered) / static_cast<float>(g_sightTics),
                     static_cast<float>(g_sightMicros) / 1000.0f / static_cast<float>(g_sightTics));
        if (g_sightTics > 0) {
            const auto t = static_cast<float>(g_sightTics);
            auto ms = [t](int part) {
                return static_cast<float>(g_partMicros[part]) / 1000.0f / t;
            };
            auto n = [](int part) { return static_cast<int>(g_partCount[part] / g_sightTics); };
            I_Printf("perf game: players %.2f | monsters %.2f (%d) | things %.2f (%d) | "
                     "sectors %.2f (%d) | specials %.2f ms/tic\n",
                     ms(0), ms(1), n(1), ms(2), n(2), ms(3), n(3), ms(4));
        }
        for (int i = 0; i < kGameParts; ++i)
            g_partMicros[i] = g_partCount[i] = 0;
        g_sightMicros = 0;
        g_sightChecks = g_sightTraced = g_sightRemembered = 0;
        g_sightTics = 0;
        if (g_hwFrames > 0) {
            const auto n = static_cast<float>(g_hwFrames);
            auto ms = [n](std::uint32_t micros) {
                return static_cast<float>(micros) / 1000.0f / n;
            };
            I_Printf("perf hw: setup %.2f, walk %.2f, sprites %.2f, submit %.2f ms/frame | "
                     "%d subsectors, %d polygons (%d dropped, %d clipped), %d vertices\n",
                     ms(g_hwTotal.setupMicros), ms(g_hwTotal.walkMicros),
                     ms(g_hwTotal.spritesMicros), ms(g_hwTotal.submitMicros),
                     g_hwTotal.subsectors / g_hwFrames, g_hwTotal.polygons / g_hwFrames,
                     g_hwTotal.dropped / g_hwFrames, g_hwTotal.clipped / g_hwFrames,
                     g_hwTotal.vertices / g_hwFrames);
            if (g_hwTotal.testMicros + g_hwTotal.clipMicros + g_hwTotal.emitMicros +
                    g_hwTotal.sendMicros >
                0)
                I_Printf("perf hw renderer: test %.2f, clip %.2f, emit %.2f, send %.2f ms/frame | "
                         "%d batched draws/frame\n",
                         ms(g_hwTotal.testMicros), ms(g_hwTotal.clipMicros),
                         ms(g_hwTotal.emitMicros), ms(g_hwTotal.sendMicros),
                         g_hwTotal.batches / g_hwFrames);
            if (g_hwTotal.walkSwitches > 0) {
                const std::uint32_t* p = g_hwTotal.walkPartMicros;
                I_Printf("perf hw walk: tree %.2f, rooms %.2f, floors %.2f, walls %.2f, things "
                         "%.2f, sky %.2f ms/frame (%d clock readings)\n",
                         ms(p[0]), ms(p[1]), ms(p[2]), ms(p[3]), ms(p[4]), ms(p[5]),
                         g_hwTotal.walkSwitches / g_hwFrames);
            }
            const int binds = g_hwTotal.vramHits + g_hwTotal.vramCopies + g_hwTotal.vramMisses;
            if (binds > 0)
                I_Printf("perf hw vram: %d KB held | %d binds/frame: %d from vram, %d from ram | "
                         "%d copied (%.1f KB) in %d frames\n",
                         static_cast<int>(g_hwTotal.vramHeldBytes / 1024), binds / g_hwFrames,
                         g_hwTotal.vramHits / g_hwFrames, g_hwTotal.vramMisses / g_hwFrames,
                         g_hwTotal.vramCopies,
                         static_cast<float>(g_hwTotal.vramCopiedBytes) / 1024.0f, g_hwFrames);
        }
    }
    reportSamples();
    reportCounters(g_hwFrames);
    g_hwTotal = {};
    g_hwFrames = 0;
}

const PerfReport& PERF_Report()
{
    return g_report;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_hwFrames, g_gpuMicros, g_partCount, g_sightTics, g_diskLogged, g_partMicros,
         g_sightChecks, g_sightMicros, g_sightTraced, g_sightRemembered, g_windowStart,
         g_displayMicros, g_sectionMicros, g_secondsSinceLog, g_audioBusyAtStart, g_tics, g_frames,
         g_report, g_hwTotal, g_lastFrameAt, g_worstFrame, g_hitches, g_bigHitches, g_hitchLines,
         g_diskAtFrame, g_purgesAtFrame, g_purgesLogged, g_ticAtFrame);

} // namespace engine
