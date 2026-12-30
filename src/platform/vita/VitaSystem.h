// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Vita's clock, memory, dialogs and log.
//
#pragma once

#include "../Platform.h"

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
    int today() const override;
    void log(const char* message) override;
    void flushLog() override;

private:
    // HW TEST SAMPLE: counts profilePhase some 5,000 times a second, on a
    // core of its own (the game's stays undisturbed).
    static int samplerEntry(unsigned int args, void* argp);
    int samplerThread_ = -1;
    volatile bool samplerStop_ = false;

    // A message box: true if YES was chosen (yesNo), else when closed.
    bool messageBox(const char* text, bool yesNo);

    std::string logFolder_;
    std::string logPending_;
    bool logging_ = false;
    bool logStarted_ = false; // (this run's log begun: the file made anew)
};

} // namespace vita
