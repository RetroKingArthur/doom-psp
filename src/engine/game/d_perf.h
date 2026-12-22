// SPDX-License-Identifier: GPL-2.0-or-later
//
// Frame-time breakdown for the FPS counter: where each frame's time goes,
// averaged over the last second, shown on screen and written to the log
// every few seconds (to diagnose speed on real hardware).
//
#pragma once

#include <cstdint>

namespace engine {

enum class PerfSection
{
    Game,    // game logic (G_Ticker)
    View,    // drawing the 3D view
    Draw2D,  // HUD, status bar, menus (derived: display - view - present)
    Present, // handing the frame to the display (includes the GPU wait)
    Count
};

struct PerfReport
{
    int framesPerSecond = 0;
    int ticsPerSecond = 0; // game speed (35 = full)
    float msPerFrame[static_cast<int>(PerfSection::Count)] = {};
    float msPerTic = 0;              // game logic per tic
    float gpuWaitMs = 0;             // waiting for the GPU (per frame)
    int audioPercent = 0;            // main-CPU time producing audio
    bool audioOnCoprocessor = false; // produced on the Media Engine // CPU used by the audio thread
};

// Measures one section; sections do not nest.
class PerfScope
{
public:
    explicit PerfScope(PerfSection section);
    ~PerfScope();
    PerfScope(const PerfScope&) = delete;
    PerfScope& operator=(const PerfScope&) = delete;

private:
    PerfSection section_;
    std::uint64_t start_;
};

// A game tic ran.
void PERF_Tic();

// Time D_Display took in all (the 2D share is what view and present leave).
void PERF_AddDisplayMicros(std::uint64_t micros);

// After each presented frame: adds the display's waits and rolls the
// averages over once a second.
void PERF_FrameDone();

const PerfReport& PERF_Report();

// LOGGING: the machine in the log (platform::System's facts and state), the
// WADS folder's files and the settings not at their defaults; at start, and
// as LOGGING is turned on. (The player sends the DEBUG folder's logs.)
// With it on, the reports go to the log every few seconds as with SHOW FPS,
// with each window's worst frame and its hitches (a frame of 50 ms or more
// in play, a line each with what came with it: lumps read, blocks purged),
// the machine's state and the settings changed.
void PERF_LogSystem();

// One frame of the hardware view: where its time went (microseconds) and
// what it drew. Averaged and logged with the frame times.
struct HwFrameStats
{
    std::uint32_t setupMicros = 0;   // camera, geometry check, scene start
    std::uint32_t walkMicros = 0;    // sky and BSP walk, drawing as it goes
    std::uint32_t spritesMicros = 0; // the translucent pass
    std::uint32_t submitMicros = 0;  // endScene
    int subsectors = 0;              // drawn
    int polygons = 0;                // sent to the renderer
    int dropped = 0;                 // of those: outside the view
    int clipped = 0;                 // of those: crossing its edge
    int vertices = 0;                // sent to the hardware
    // HW TEST PROFILE: the renderer's own stages, inside the walk.
    std::uint32_t testMicros = 0; // polygons against the view
    std::uint32_t clipMicros = 0; // clipping those crossing its edge
    std::uint32_t emitMicros = 0; // writing them for the hardware
    std::uint32_t sendMicros = 0; // sending them (sorted, batched)
    int batches = 0;              // draws of several polygons
    // HW TEST PROFILE: the walk by part, each with the renderer calls it
    // makes (r_hw.cpp's WalkPart), and the clock readings that took.
    std::uint32_t walkPartMicros[6] = {};
    int walkSwitches = 0;
    // Textures in video memory (a backend keeping them there): binds from
    // it, copies into it (bytes), binds from main memory; bytes held.
    int vramHits = 0;
    int vramCopies = 0;
    int vramMisses = 0;
    std::uint32_t vramCopiedBytes = 0;
    std::uint32_t vramHeldBytes = 0;
};
void PERF_AddHwFrame(const HwFrameStats& frame);

// Sight checks (P_CheckSight), while the FPS counter is on: each one's
// time, and whether the map's REJECT table settled it or a trace through
// the map was needed. Logged with the frame times.
bool PERF_Measuring();
// (remembered: settled by a wall remembered, p_sight's, without a trace.)
void PERF_AddSight(std::uint32_t micros, bool traced, bool remembered);

// The game tic's parts (P_Ticker), while the FPS counter is on: time and
// how many were run. Logged with the frame times.
enum class PerfGamePart
{
    Players,  // P_PlayerThink
    Monsters, // things that count as kills
    Things,   // every other thing (projectiles, decorations, items...)
    Sectors,  // other thinkers: doors, lifts, lights, scrollers...
    Specials, // P_UpdateSpecials, P_RespawnSpecials
    Count
};
void PERF_AddGamePart(PerfGamePart part, std::uint32_t micros, int count);

} // namespace engine
