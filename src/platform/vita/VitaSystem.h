// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Vita's clock, memory, dialogs and log.
//
#pragma once

#include <functional>

#include "../Platform.h"

#include <atomic>
#include <string>

namespace vita {

class VitaSystem final : public platform::System
{
public:
    // At start, before anything else: the clocks, the system's utilities.
    void boot();
    // The log's file (doom.log, with LOGGING on) in `folder` (made when
    // something is written).
    void setLogFolder(std::string folder) { logFolder_ = std::move(folder); }

    std::uint64_t microseconds() const override;
    void sleepMicroseconds(std::uint32_t us) override;
    void* allocateZone(std::size_t& size) override;
    void freeZone(void* zone) override;
    bool quitRequested() const override { return false; }
    std::string ownerName() override;
    void setLogging(bool on) override { logging_ = on; }
    std::vector<std::string> systemFacts() override;
    [[noreturn]] void fatalError(const char* message) override;
    void showMessage(const char* message) override;
    bool askYesNo(const char* question) override;
    [[noreturn]] void exit() override;
    void noteActivity() override;
    void sample(bool on) override;
    bool startAnimation(void (*frame)(), int periodMs) override;
    void stopAnimation() override;
    bool startOnCore(void (*job)(void*), void* arg) override;
    void finishOnCore() override;
    int today() const override;
    void log(const char* message) override;
    void flushLog() override;

    // A system dialog already begun (its Init called): drawn until `open`
    // says it is done (the loading wheel paused meanwhile).
    void runDialog(const std::function<bool()>& open);

private:
    // HW TEST SAMPLE: counts profilePhase some 5,000 times a second, on a
    // core of its own (the game's stays undisturbed).
    static int samplerEntry(unsigned int args, void* argp);
    int samplerThread_ = -1;

    // startOnCore's: a thread on the third core for the program's run,
    // given a job at a time (start, then done).
    static int coreEntry(unsigned int args, void* argp);
    int coreThread_ = -1, coreStart_ = -1, coreDone_ = -1;
    bool coreTried_ = false;
    void (*coreJob_)(void*) = nullptr;
    void* coreArg_ = nullptr;
    volatile bool samplerStop_ = false;

    // startAnimation's: its thread (-1: none), on a core of its own, what
    // it draws, how often, and the flag that ends it.
    static int animationEntry(unsigned int args, void* argp);
    int animationThread_ = -1;
    void (*animationFrame_)() = nullptr;
    int animationPeriodUs_ = 0;
    std::atomic<bool> animationStop_{false};

    // A message box: true if YES was chosen (yesNo), else when closed.
    bool messageBox(const char* text, bool yesNo);

    std::string logFolder_;
    std::string logPending_;
    bool logging_ = false;
    bool logStarted_ = false; // (this run's log begun: the file made anew)
};

} // namespace vita
