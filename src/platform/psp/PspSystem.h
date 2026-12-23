// SPDX-License-Identifier: GPL-2.0-or-later
//
// Kernel services: timing, memory, power and lifecycle (HOME-button exit).
//
#pragma once

#include "../Platform.h"

#include <pspthreadman.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace psp {

class PspSystem final : public platform::System
{
public:
    PspSystem();

    // Raises the CPU/bus clock and installs the HOME-button exit callback.
    void boot();

    // Mirrors debug output into `folder` + doom.log (in addition to
    // stdout), opened at the first write with logging on (SETTINGS:
    // LOGGING; off, nothing is made there): the folder made, the last two
    // runs' logs kept (doom.1.log, doom.2.log).
    void setLogFolder(platform::FileSystem* files, std::string folder)
    {
        logFiles_ = files;
        logFolder_ = std::move(folder);
        logPath_ = logFolder_ + "doom.log";
    }

    std::uint64_t microseconds() const override;
    void sleepMicroseconds(std::uint32_t us) override;
    void* allocateZone(std::size_t& size) override;
    void freeZone(void* zone) override;
    std::size_t largestHeapBlock() override;
    // More memory than a PSP-1000's 32 MB (its extra 32 MB on and free):
    // allocateZone's test, before the zone.
    bool spareMemory();
    // The last zone was made with the extra memory there (a 64 MB PSP's).
    bool zoneMadeRoomy() const { return roomy_; }
    std::size_t heapInUse() override;
    bool quitRequested() const override { return quitRequested_.load(); }
    bool hardwareAddress(std::uint8_t (&address)[6]) override;
    std::string ownerName() override;
    void setLogging(bool on) override;
    [[noreturn]] void fatalError(const char* message) override;
    void showMessage(const char* message) override;
    bool askYesNo(const char* question) override;
    [[noreturn]] void exit() override;
    void startBackground(const std::function<void()>& job) override;
    void finishBackground() override;
    bool startWorker(const std::function<void()>& job) override;
    void finishWorker() override;
    bool startAnimation(void (*frame)(), int periodMs) override;
    void stopAnimation() override;
    void keepAwake(bool awake) override;
    void noteActivity() override;
    void sample(bool on) override;
    bool counters(CpuCounters& out) override;
    int today() const override;
    bool startProgram(const std::string& path) override;

    void log(const char* message) override;
    void flushLog() override;
    std::vector<std::string> systemFacts() override;
    std::string systemState() override;

    // Incremented every time the console resumes from sleep. Memory Stick
    // file handles opened before a sleep are invalid afterwards, so open
    // files compare this to reopen themselves (see PspFileSystem).
    static unsigned resumeGeneration() { return resumeGeneration_.load(); }
    // Bumped as the console starts going to sleep (before it does).
    static unsigned suspendGeneration() { return suspendGeneration_.load(); }

private:
    static int exitCallback(int arg1, int arg2, void* common);
    static int powerCallback(int unknown, int powerInfo, void* common);
    static int callbackThread(unsigned int args, void* argp);

    static std::atomic<bool> quitRequested_;
    static std::atomic<unsigned> resumeGeneration_;
    bool keptAwake_ = false; // keepAwake's (scePowerLock held)
    static std::atomic<unsigned> suspendGeneration_;
    void openLog();
    std::unique_ptr<platform::File> logFile_;
    platform::FileSystem* logFiles_ = nullptr;
    std::string logFolder_;
    std::string logPath_;
    bool logOpened_ = false; // (tried: once a run)
    bool logging_ = true;    // doom.log written (SETTINGS: LOGGING)
    // allocateZone's, for systemFacts: the largest block free then, and
    // whether it took it for a PSP with more memory than the PSP-1000's.
    std::size_t memoryAtZone_ = 0;
    bool roomy_ = false;
    // Messages not yet written to logFile_ (see flushLog); logged from
    // several threads, hence the lock.
    std::string logPending_;
    SceLwMutexWorkarea logMutex_{};
    bool logMutexCreated_ = false;
    // startBackground's: its thread (-1: none) and job.
    SceUID backgroundThread_ = -1;
    std::function<void()> backgroundJob_;
    static int backgroundEntry(SceSize args, void* argp);
    SceUID workerThread_ = -1;
    std::function<void()> workerJob_;
    static int workerEntry(SceSize args, void* argp);
    // startAnimation's: its thread (-1: none), what it draws, how often,
    // and whether to stop.
    SceUID animationThread_ = -1;
    void (*animationFrame_)() = nullptr;
    int animationPeriodUs_ = 0;
    std::atomic<bool> animationStop_{false};
    static int animationEntry(SceSize args, void* argp);
    static int samplerEntry(SceSize args, void* argp);
    SceUID samplerThread_ = -1;
    volatile bool samplerStop_ = false;
};

} // namespace psp
