// SPDX-License-Identifier: GPL-2.0-or-later
#include "PspSystem.h"

#include "PspCrash.h"
#include "PspShots.h"

#include "PspDialogs.h"
#include "SceIo.h"

#include <malloc.h>
#include <pspkernel.h>
#include <pspmodulemgr.h>
#include <psploadexec.h>
#include <psploadexec_kernel.h> // (SceKernelLoadExecVSHParam: startProgram)
#include <psppower.h>
#include <psprtc.h>
#include <psputility.h>
#include <pspwlan.h>

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <iterator>
#include <cstring>


namespace psp {

std::atomic<bool> PspSystem::quitRequested_{false};
std::atomic<unsigned> PspSystem::resumeGeneration_{0};
std::atomic<unsigned> PspSystem::suspendGeneration_{0};

namespace {

// Zone sizing. Leave headroom in the newlib heap for what is outside the
// zone: the C++ runtime, the WADs' tables and read buffers, the sounds, a
// level's geometry where the zone has no room for it (core/z_alloc.h).
// Where it runs out the program ends (Legacy of Rust with Crispy n Brutal
// takes 4 MB of it before its first level), so the 52 MB models leave it
// more, and their zone stops at 32 MB.
constexpr std::size_t kZoneMax = 32u * 1024 * 1024;
constexpr std::size_t kZoneMin = 6u * 1024 * 1024;
constexpr std::size_t kZoneStep = 1u * 1024 * 1024;
constexpr std::size_t kHeapHeadroom = 3u * 1024 * 1024;
// (Enough, when it is a piece of its own: a level's geometry fits.)
constexpr std::size_t kHeapHeadroomLeast = 2u * 1024 * 1024;
// The same where there is memory for it (not a PSP-1000's).
constexpr std::size_t kRoomy = 28u * 1024 * 1024;
constexpr std::size_t kRoomyHeadroom = 6u * 1024 * 1024;
constexpr std::size_t kRoomyHeadroomLeast = 5u * 1024 * 1024;

// How long the HOME-menu exit waits for the game to shut down cleanly
// (saving its configuration) before forcing termination.
constexpr int kGracefulExitMs = 3000;

} // namespace

PspSystem::PspSystem()
{
    logMutexCreated_ = sceKernelCreateLwMutex(&logMutex_, "doom_log", PSP_LW_MUTEX_ATTR_RECURSIVE,
                                              0, nullptr) == 0;
}

void PspSystem::boot()
{
    // Doom is CPU-bound (software renderer); run at the maximum clock.
    scePowerSetClockFrequency(333, 333, 166);

    const SceUID thid = sceKernelCreateThread("doom_callbacks", &PspSystem::callbackThread, 0x11,
                                              0xFA0, PSP_THREAD_ATTR_USER, nullptr);
    if (thid >= 0)
        sceKernelStartThread(thid, 0, nullptr);
}

int PspSystem::exitCallback(int /*arg1*/, int /*arg2*/, void* /*common*/)
{
    // Ask the main loop to quit gracefully; force it if it does not.
    quitRequested_ = true;
    for (int waited = 0; waited < kGracefulExitMs; waited += 50)
        sceKernelDelayThread(50 * 1000);
    sceKernelExitGame();
    return 0;
}

int PspSystem::powerCallback(int /*unknown*/, int powerInfo, void* /*common*/)
{
    if (powerInfo & PSP_POWER_CB_SUSPENDING)
        ++suspendGeneration_;
    if (powerInfo & PSP_POWER_CB_RESUME_COMPLETE)
        ++resumeGeneration_;
    return 0;
}

int PspSystem::callbackThread(unsigned int /*args*/, void* /*argp*/)
{
    const int cbid = sceKernelCreateCallback("doom_exit", &PspSystem::exitCallback, nullptr);
    sceKernelRegisterExitCallback(cbid);

    const int powerCb = sceKernelCreateCallback("doom_power", &PspSystem::powerCallback, nullptr);
    scePowerRegisterCallback(-1, powerCb); // -1: any free slot
    sceKernelSleepThreadCB();
    return 0;
}

std::uint64_t PspSystem::microseconds() const
{
    return sceKernelGetSystemTimeWide();
}

void PspSystem::sleepMicroseconds(std::uint32_t us)
{
    sceKernelDelayThread(us);
}

// Largest block malloc can currently provide. The result goes through a
// volatile so the compiler cannot elide the malloc/free pair and assume
// success (it is allowed to for a result that is only null-checked).
static std::size_t largestAllocatable(std::size_t upTo)
{
    std::size_t lo = 0, hi = upTo + 1;
    while (hi - lo > 64 * 1024) {
        const std::size_t mid = lo + (hi - lo) / 2;
        void* volatile block = std::malloc(mid);
        if (block) {
            std::free(block);
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

// The heap's free memory in all, in its pieces (the largest first; those
// of 64 KiB and more, up to `upTo` in all), and (pieces) their sizes for the
// log.
static std::size_t freeInAll(std::size_t upTo, std::string* pieces = nullptr)
{
    std::vector<void*> held;
    std::size_t total = 0;
    while (total < upTo && held.size() < 16) {
        const std::size_t piece = largestAllocatable(upTo - total);
        void* block = piece ? std::malloc(piece) : nullptr;
        if (!block)
            break;
        held.push_back(block);
        total += piece;
        if (pieces)
            *pieces += (pieces->empty() ? "" : ", ") + std::to_string(piece / 1024);
    }
    for (void* block : held)
        std::free(block);
    return total;
}

void* PspSystem::allocateZone(std::size_t& size)
{
    // Size the zone from what is really free, so it adapts to the 24 MB
    // (PSP-1000) and 52 MB (PSP-2000 and later) models, keeping headroom
    // for everything that lives outside the zone: beside it, where the free
    // memory is in two pieces (after another game: the last zone's and the
    // rest), else out of it. The headroom counts the free memory in all its
    // pieces (the launcher's own, freed among what it keeps: 2 MB on a
    // PSP-1000's 32 MB, in pieces of 640 KB at most), the zone made smaller
    // only by what is still missing.
    const auto rounded = [](std::size_t bytes) { return bytes & ~(kZoneStep / 16 - 1); };
    const std::size_t available = largestAllocatable(kZoneMax + kRoomyHeadroom);
    const bool roomy = available >= kRoomy;
    memoryAtZone_ = available;
    roomy_ = roomy;
    const std::size_t headroom = roomy ? kRoomyHeadroom : kHeapHeadroom;
    std::size_t want = rounded(std::min(available, kZoneMax));
    void* block = want >= kZoneMin ? std::malloc(want) : nullptr;
    const std::size_t beside = block ? largestAllocatable(headroom) : 0;
    std::string pieces;
    const std::size_t outside = block ? freeInAll(headroom, &pieces) : 0;
    if (beside < (roomy ? kRoomyHeadroomLeast : kHeapHeadroomLeast) && outside < headroom) {
        std::free(block);
        const std::size_t missing = headroom - outside;
        want = available > missing ? rounded(std::min(available - missing, kZoneMax)) : 0;
        block = want >= kZoneMin ? std::malloc(want) : nullptr;
    }
    size = block ? want : 0;
    log(("zone: the free memory beside the largest block, in pieces: " +
         (pieces.empty() ? std::string("none") : pieces + " KiB") + " (" +
         std::to_string(outside / 1024) + " KiB in all, " + std::to_string(headroom / 1024) +
         " kept outside the zone)\n")
            .c_str());
    return block;
}

bool PspSystem::spareMemory()
{
    return largestAllocatable(kZoneMax + kRoomyHeadroom) >= kRoomy;
}

void PspSystem::freeZone(void* zone)
{
    std::free(zone);
}

std::size_t PspSystem::heapInUse()
{
    return static_cast<std::size_t>(mallinfo().uordblks);
}

std::size_t PspSystem::largestHeapBlock()
{
    return largestAllocatable(64u * 1024 * 1024);
}

// KUBridge's (KUBridge.S): the model, as the kernel has it (0: the
// PSP-1000; custom firmware only).
extern "C" int kuKernelGetModel(void);
// SystemCtrl's (SystemCtrlForUser.S): the custom firmware's versions.
extern "C" int sctrlHENGetVersion(void);
extern "C" int sctrlHENGetMinorVersion(void);
extern "C" int sctrlSEGetVersion(void);
// KernelCall.c: the board's chips (Tachyon, Baryon, Pommel; 0 unknown).
extern "C" int kboardversions(unsigned* out);

namespace {

std::string modelName(int model)
{
    // The generation is model + 1 ("01g": the PSP-1000).
    switch (model) {
    case 0:
        return "PSP-1000 (01g)";
    case 1:
        return "PSP-2000 (02g)";
    case 2:
    case 3:
    case 6:
    case 8:
        return "PSP-3000 (0" + std::to_string(model + 1) + "g)";
    case 4:
        return "PSP Go (05g)";
    case 10:
        return "PSP Street E1000 (11g)";
    default:
        return model < 0 ? "unknown (no kernel bridge)" : "unknown (" + std::to_string(model) + ")";
    }
}

std::string firmwareName(int devkit)
{
    // 0x06060110: 6.61.
    char text[16];
    std::snprintf(text, sizeof text, "%d.%d%d", (devkit >> 24) & 0xff, (devkit >> 16) & 0xff,
                  (devkit >> 8) & 0xff);
    return text;
}

std::string kib(std::size_t bytes)
{
    return std::to_string(bytes / 1024) + " KiB";
}

const char* languageName(int language)
{
    static const char* const kNames[] = {"Japanese",
                                         "English",
                                         "French",
                                         "Spanish",
                                         "German",
                                         "Italian",
                                         "Dutch",
                                         "Portuguese",
                                         "Russian",
                                         "Korean",
                                         "Chinese (traditional)",
                                         "Chinese (simplified)"};
    return language >= 0 && language < static_cast<int>(std::size(kNames)) ? kNames[language]
                                                                           : "other";
}

std::string hex(unsigned value)
{
    char text[16];
    std::snprintf(text, sizeof text, "0x%08X", value);
    return text;
}

} // namespace

std::vector<std::string> PspSystem::systemFacts()
{
    std::vector<std::string> facts;
    facts.push_back("model: " + modelName(kuKernelGetModel()));
    facts.push_back("firmware: " + firmwareName(sceKernelDevkitVersion()));
    // The custom firmware (ARK's SE version is 5), as its SystemCtrl says.
    char custom[96];
    std::snprintf(custom, sizeof custom, "custom firmware: HEN %d.%d, SE %d", sctrlHENGetVersion(),
                  sctrlHENGetMinorVersion(), sctrlSEGetVersion());
    facts.push_back(custom);
    // The board: its chips' revisions (Tachyon, Baryon, Pommel tell the
    // TA-0xx motherboard).
    unsigned board[3] = {};
    if (kboardversions(board) >= 0)
        facts.push_back("board: Tachyon " + hex(board[0]) + ", Baryon " + hex(board[1]) +
                        ", Pommel " + hex(board[2]));
    else
        facts.push_back("board: unknown (no kernel bridge)");
    // The program itself in memory: its code and data, and its arrays of a
    // fixed size (all of it out of the memory the game has).
    SceKernelModuleInfo module{};
    module.size = sizeof module;
    if (sceKernelQueryModuleInfo(
            sceKernelGetModuleIdByAddress(reinterpret_cast<const void*>(&modelName)), &module) >=
        0) {
        char program[128];
        std::snprintf(program, sizeof program,
                      "program: code %u KiB, data %u KiB, fixed arrays %u KiB (%u KiB in all)",
                      module.text_size / 1024, module.data_size / 1024, module.bss_size / 1024,
                      (module.text_size + module.data_size + module.bss_size) / 1024);
        facts.push_back(program);
    }
    if (logFiles_)
        facts.push_back("runs from: " + logFiles_->programDirectory());
    // The system's settings that change the game: which button confirms, the
    // language.
    int swap = 0, language = 0;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &swap);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &language);
    facts.push_back(std::string("system settings: ") + (swap == 0 ? "circle" : "cross") +
                    " confirms, " + languageName(language));
    // What the game had (the heap: all user memory but the kernel's share,
    // main.cpp): 24 MB of it on a PSP-1000, or one with its extra memory
    // off; some 52 MB with it.
    // (Before the zone is made: what is free now, as allocateZone will see.)
    const std::size_t free =
        memoryAtZone_ ? memoryAtZone_ : largestAllocatable(kZoneMax + kRoomyHeadroom);
    const bool roomy = memoryAtZone_ ? roomy_ : free >= kRoomy;
    char memory[160];
    std::snprintf(memory, sizeof memory, "memory: %s free %s (%s)", kib(free).c_str(),
                  memoryAtZone_ ? "when the zone was made" : "before the zone",
                  roomy ? "the extra memory: a bigger zone" : "32 MB, as a PSP-1000's");
    facts.push_back(memory);
    facts.push_back("kernel memory free: " + kib(sceKernelTotalFreeMemSize()) + " (largest " +
                    kib(sceKernelMaxFreeMemSize()) + ")");
    facts.push_back(std::string("Wi-Fi switch: ") + (sceWlanGetSwitchState() == 1 ? "on" : "off"));
    if (logFiles_) {
        const std::int64_t stick = logFiles_->freeBytes(logFolder_);
        if (stick >= 0)
            facts.push_back("Memory Stick free: " + std::to_string(stick / (1024 * 1024)) + " MB");
    }
    return facts;
}

std::string PspSystem::systemState()
{
    // The clock (a plugin or the battery may hold it down), the battery,
    // the memory left beside the zone, the sleeps so far.
    // (A reading out of range, as an emulator's: left out.)
    char battery[96] = "no battery";
    if (scePowerIsBatteryExist()) {
        const int percent = scePowerGetBatteryLifePercent();
        const int celsius = scePowerGetBatteryTemp();
        const int millivolts = scePowerGetBatteryVolt();
        int n = std::snprintf(battery, sizeof battery, "battery %d%%%s%s", percent,
                              scePowerIsPowerOnline() ? ", plugged in" : "",
                              scePowerIsBatteryCharging() ? ", charging" : "");
        if (celsius > 0 && celsius < 100)
            n += std::snprintf(battery + n, sizeof battery - n, ", %d C", celsius);
        if (millivolts > 2000 && millivolts < 6000)
            std::snprintf(battery + n, sizeof battery - n, ", %d mV", millivolts);
    }
    const struct mallinfo heap = mallinfo();
    char line[256];
    std::snprintf(line, sizeof line,
                  "cpu %d MHz, bus %d MHz | %s | heap free %d KiB of %d | kernel free %d KiB | "
                  "slept %u times",
                  scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt(), battery,
                  heap.fordblks / 1024, heap.arena / 1024,
                  static_cast<int>(sceKernelTotalFreeMemSize() / 1024), suspendGeneration_.load());
    return line;
}

void PspSystem::fatalError(const char* message)
{
    shots::unwatch(); // (the driver would call into a program gone)
    stopAnimation();  // (the dialog draws with the GE alone)
    log(message);
    flushLog();
    // Closed before the dialog: the player may well switch the PSP off on
    // it, and a file left open keeps its old size on the Memory Stick.
    logFile_.reset();
    showMessageDialog(message);
    sceKernelExitGame();
    std::abort();
}

void PspSystem::showMessage(const char* message)
{
    log(message);
    showMessageDialog(message);
}

bool PspSystem::askYesNo(const char* question)
{
    log(question);
    const bool yes = askYesNoDialog(question);
    log(yes ? "(yes)\n" : "(no)\n");
    return yes;
}

bool PspSystem::hardwareAddress(std::uint8_t (&address)[6])
{
    std::uint8_t mac[8] = {}; // (the call may write past six)
    if (sceWlanGetEtherAddr(mac) < 0)
        return false;
    std::memcpy(address, mac, 6);
    return std::any_of(address, address + 6, [](std::uint8_t b) { return b != 0; });
}

std::string PspSystem::ownerName()
{
    char name[128] = {};
    if (sceUtilityGetSystemParamString(PSP_SYSTEMPARAM_ID_STRING_NICKNAME, name, sizeof(name)) < 0)
        return {};
    return name;
}

// Above the game's thread (0x20: started at once, and back to waiting on
// the Memory Stick), below the audio's and the system callbacks'.
constexpr int kBackgroundPriority = 0x18;
constexpr int kBackgroundStack = 32 * 1024;

int PspSystem::backgroundEntry(SceSize /*args*/, void* argp)
{
    (*static_cast<PspSystem**>(argp))->backgroundJob_();
    sceKernelExitThread(0);
    return 0;
}

void PspSystem::startBackground(const std::function<void()>& job)
{
    finishBackground();
    backgroundJob_ = job;
    backgroundThread_ =
        sceKernelCreateThread("doom_background", &PspSystem::backgroundEntry, kBackgroundPriority,
                              kBackgroundStack, PSP_THREAD_ATTR_USER, nullptr);
    if (backgroundThread_ < 0) {
        // (No thread: done here, now.)
        backgroundThread_ = -1;
        backgroundJob_();
        backgroundJob_ = nullptr;
        return;
    }
    PspSystem* self = this;
    sceKernelStartThread(backgroundThread_, sizeof(self), &self);
}

void PspSystem::finishBackground()
{
    if (backgroundThread_ < 0)
        return;
    sceKernelWaitThreadEnd(backgroundThread_, nullptr);
    sceKernelDeleteThread(backgroundThread_);
    backgroundThread_ = -1;
    backgroundJob_ = nullptr;
}

// Below the program's thread (0x20): it runs while that one sleeps. Its
// stack is of the memory outside the heap (main.cpp: PSP_HEAP_SIZE_KB), as
// the network's own memory is: what it took more, the Wi-Fi lacked.
constexpr int kWorkerPriority = 0x28;
constexpr int kWorkerStack = 32 * 1024; // (a secure connection: 9 KB used)

int PspSystem::workerEntry(SceSize /*args*/, void* argp)
{
    PspSystem& self = **static_cast<PspSystem**>(argp);
    self.workerJob_();
    char line[80];
    std::snprintf(line, sizeof(line), "PspSystem: the worker left %d of its stack's %d bytes\n",
                  sceKernelGetThreadStackFreeSize(0), kWorkerStack);
    self.log(line);
    sceKernelExitThread(0);
    return 0;
}

bool PspSystem::startWorker(const std::function<void()>& job)
{
    if (workerThread_ >= 0)
        return false;
    workerJob_ = job;
    workerThread_ = sceKernelCreateThread("doom_worker", &PspSystem::workerEntry, kWorkerPriority,
                                          kWorkerStack, PSP_THREAD_ATTR_USER, nullptr);
    if (workerThread_ < 0) {
        workerThread_ = -1;
        workerJob_ = nullptr;
        return false;
    }
    PspSystem* self = this;
    sceKernelStartThread(workerThread_, sizeof(self), &self);
    return true;
}

void PspSystem::finishWorker()
{
    if (workerThread_ < 0)
        return;
    sceKernelWaitThreadEnd(workerThread_, nullptr);
    sceKernelDeleteThread(workerThread_);
    workerThread_ = -1;
    workerJob_ = nullptr;
}

// Above the game's thread and the background writer's (a frame on time
// whatever they do), below the audio's and the system callbacks'.
constexpr int kAnimationPriority = 0x16;
constexpr int kAnimationStack = 32 * 1024;

// HW TEST SAMPLE: above every other thread, so its samples fall evenly
// whatever they do; asleep between them.
constexpr int kSamplerPriority = 0x0f;
constexpr SceUInt kSampleUs = 200;

int PspSystem::samplerEntry(SceSize /*args*/, void* argp)
{
    PspSystem& self = **static_cast<PspSystem**>(argp);
    while (!self.samplerStop_) {
        sceKernelDelayThread(kSampleUs);
        ++platform::profileSamples[platform::profilePhase.load(std::memory_order_relaxed) %
                                   static_cast<int>(platform::Phase::Count)];
    }
    sceKernelExitThread(0);
    return 0;
}

void PspSystem::sample(bool on)
{
    if (on == (samplerThread_ >= 0))
        return;
    if (!on) {
        samplerStop_ = true;
        sceKernelWaitThreadEnd(samplerThread_, nullptr);
        sceKernelDeleteThread(samplerThread_);
        samplerThread_ = -1;
        return;
    }
    samplerStop_ = false;
    samplerThread_ = sceKernelCreateThread("doom_sampler", &PspSystem::samplerEntry,
                                           kSamplerPriority, 4096, PSP_THREAD_ATTR_USER, nullptr);
    if (samplerThread_ < 0) {
        samplerThread_ = -1;
        return;
    }
    PspSystem* self = this;
    sceKernelStartThread(samplerThread_, sizeof(self), &self);
}

// The console's clock; but a PSP whose battery ran flat has forgotten the
// date (it says 2011, or 1970), and a day before this was built cannot be
// right: the build's then.
int PspSystem::today() const
{
    static const char kMonths[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* built = __DATE__; // "Dec 21 2026"
    const char month[4] = {built[0], built[1], built[2], 0};
    const int at = static_cast<int>(std::strstr(kMonths, month) - kMonths) / 3 + 1;
    const int buildDate = std::atoi(built + 7) * 10000 + at * 100 + std::atoi(built + 4);
    ScePspDateTime now{};
    int date = 0;
    if (sceRtcGetCurrentClock(&now, 0) >= 0)
        date = now.year * 10000 + now.month * 100 + now.day;
    return std::max(date, buildDate);
}

extern "C" int sctrlKernelLoadExecVSHWithApitype(int apitype, const char* file,
                                                 SceKernelLoadExecVSHParam* param);

// (As the program started itself again before 1.3.0's one program: custom
// firmware's loader first, a user-mode program may not start one from the
// Memory Stick itself; the system's own if it returned, as an emulator's.)
bool PspSystem::startProgram(const std::string& path)
{
    finishBackground(); // (a file half written: finished first)
    stopAnimation();
    log(("update: starting " + path + "\n").c_str());
    flushLog(); // (left open: should it not start, that is said after)
    SceKernelLoadExecParam param{};
    param.size = sizeof(param);
    param.args = static_cast<SceSize>(path.size() + 1);
    param.argp = const_cast<char*>(path.c_str());
    // As ARK's own menu does: apitype 0x141 (a homebrew on the Memory
    // Stick; 0x152 on a PSP Go's own storage), key "game".
    SceKernelLoadExecVSHParam vsh{};
    vsh.size = sizeof(vsh);
    vsh.args = static_cast<SceSize>(path.size() + 1);
    vsh.argp = const_cast<char*>(path.c_str());
    vsh.key = "game";
    const int apitype = path.rfind("ef0:", 0) == 0 ? 0x152 : 0x141;
    const int viaFirmware = sctrlKernelLoadExecVSHWithApitype(apitype, path.c_str(), &vsh);
    const int viaSystem = sceKernelLoadExec(path.c_str(), &param);
    // Returned: both failed. Said in the log (closed: appended to).
    char line[96];
    std::snprintf(line, sizeof(line),
                  "update: could not start it: custom firmware's loader %08x, the system's %08x\n",
                  static_cast<unsigned>(viaFirmware), static_cast<unsigned>(viaSystem));
    log(line);
    flushLog();
    return false;
}

extern "C" int kcounters(unsigned* out); // KernelCall.c

// The profiler registers (the SDK's PspDebugProfilerRegs), read and cleared
// in kernel mode: a bridge call, which flushes the CPU's caches, so about
// once a second (each perf report), never per frame.
bool PspSystem::counters(CpuCounters& out)
{
    unsigned regs[20] = {};
    if (kcounters(regs) < 0)
        return false;
    out = {regs[2],  regs[4],  regs[11], regs[12], regs[9],  regs[10],
           regs[13], regs[14], regs[15], regs[17], regs[18], regs[8]};
    return true;
}

int PspSystem::animationEntry(SceSize /*args*/, void* argp)
{
    PspSystem& self = **static_cast<PspSystem**>(argp);
    while (!self.animationStop_) {
        const SceUInt64 began = sceKernelGetSystemTimeWide();
        self.animationFrame_();
        const auto spent = static_cast<int>(sceKernelGetSystemTimeWide() - began);
        // (Asleep until the next frame: the game's thread runs meanwhile.)
        sceKernelDelayThread(static_cast<SceUInt>(std::max(1000, self.animationPeriodUs_ - spent)));
    }
    sceKernelExitThread(0);
    return 0;
}

bool PspSystem::startAnimation(void (*frame)(), int periodMs)
{
    stopAnimation();
    animationFrame_ = frame;
    animationPeriodUs_ = periodMs * 1000;
    animationStop_ = false;
    animationThread_ =
        sceKernelCreateThread("doom_animation", &PspSystem::animationEntry, kAnimationPriority,
                              kAnimationStack, PSP_THREAD_ATTR_USER, nullptr);
    if (animationThread_ < 0) {
        animationThread_ = -1;
        return false;
    }
    PspSystem* self = this;
    sceKernelStartThread(animationThread_, sizeof(self), &self);
    return true;
}

void PspSystem::stopAnimation()
{
    if (animationThread_ < 0)
        return;
    animationStop_ = true;
    sceKernelWaitThreadEnd(animationThread_, nullptr);
    sceKernelDeleteThread(animationThread_);
    animationThread_ = -1;
}

void PspSystem::keepAwake(bool awake)
{
    // Asleep in the middle of a load (the Memory Stick read, the loading
    // screen drawn), the console did not wake: it hung, the screen in
    // stripes. A sleep asked for meanwhile happens once this is false.
    if (awake == keptAwake_)
        return;
    keptAwake_ = awake;
    if (awake)
        scePowerLock(0);
    else
        scePowerUnlock(0);
}

void PspSystem::noteActivity()
{
    scePowerTick(PSP_POWER_TICK_SUSPEND); // (the display may still dim)
}

void PspSystem::exit()
{
    shots::unwatch();   // (the driver would call into a program gone)
    finishBackground(); // (a file half written: finished first; the wheel turning)
    stopAnimation();
    flushLog();
    logFile_.reset();
    sceKernelExitGame();
    std::abort();
}

// Each write to the Memory Stick holds the calling thread up for a few
// milliseconds and wears its flash: during play messages wait in memory
// and go out together, at a level load, past kLogFlushBytes, or on exit.
constexpr std::size_t kLogFlushBytes = 8 * 1024;

void PspSystem::setLogging(bool on)
{
    logging_ = on;
    if (on) // (what they say goes in the log)
        crash::watchFaults();
}

void PspSystem::log(const char* message)
{
    std::fputs(message, stdout);
    std::fflush(stdout);
    if (logMutexCreated_)
        sceKernelLockLwMutex(&logMutex_, 1, nullptr);
    logPending_ += message;
    const bool full = logPending_.size() >= kLogFlushBytes;
    if (logMutexCreated_)
        sceKernelUnlockLwMutex(&logMutex_, 1);
    if (full)
        flushLog();
}

void PspSystem::openLog()
{
    logOpened_ = true;
    if (!logFiles_ || logFolder_.empty())
        return;
    logFiles_->makeDirectory(logFolder_.substr(0, logFolder_.size() - 1));
    // (The two runs before are kept.)
    sceio::removeFile(logFolder_ + "doom.2.log");
    sceio::rename(logFolder_ + "doom.1.log", logFolder_ + "doom.2.log");
    sceio::rename(logPath_, logFolder_ + "doom.1.log");
    logFile_ = logFiles_->open(logPath_, platform::File::Mode::Write);
}

namespace {

// The log's file keeps no internet addresses (a player's, a server's, the
// PSP's own): each four numbers of 0 to 255 between dots made x.x.x.x
// (a port after it kept). The console has them as they are.
void maskAddresses(std::string& text)
{
    const auto digit = [&text](std::size_t i) {
        return i < text.size() && text[i] >= '0' && text[i] <= '9';
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!digit(i) || (i > 0 && (digit(i - 1) || text[i - 1] == '.')))
            continue;
        std::size_t at = i;
        int parts = 0;
        while (parts < 4) {
            std::size_t end = at;
            int value = 0;
            while (digit(end) && end - at < 3)
                value = value * 10 + (text[end++] - '0');
            if (end == at || digit(end) || value > 255)
                break;
            ++parts;
            at = end;
            if (parts < 4) {
                if (at >= text.size() || text[at] != '.')
                    break;
                ++at;
            }
        }
        if (parts == 4 && !(at < text.size() && text[at] == '.' && digit(at + 1))) {
            text.replace(i, at - i, "x.x.x.x");
            i += 6;
        }
    }
}

} // namespace

void PspSystem::flushLog()
{
    if (logMutexCreated_)
        sceKernelLockLwMutex(&logMutex_, 1, nullptr);
    if (logging_ && !logPending_.empty() && !logOpened_)
        openLog();
    if (logFile_ && logging_ && !logPending_.empty()) {
        maskAddresses(logPending_);
        logFile_->write(logPending_.data(), logPending_.size());
    }
    logPending_.clear(); // (not logging: dropped)
    if (logMutexCreated_)
        sceKernelUnlockLwMutex(&logMutex_, 1);
}

} // namespace psp
