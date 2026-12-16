// SPDX-License-Identifier: GPL-2.0-or-later
//
// GET MODS' work while the player looks around: up to two tasks at a time (a
// mod being fetched; a search or a picture), on one thread below the
// program's own (platform::System::startWorker), so that the screen never
// waits for a server. Without threads: in the caller's poll(), bit by bit.
//
// A task belongs to the thread from start() until over() hands it back;
// meanwhile only its atomics may be looked at.
//
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace engine::launcher {

class WorkerTask
{
public:
    WorkerTask() = default;
    virtual ~WorkerTask() = default;
    WorkerTask(const WorkerTask&) = delete;
    WorkerTask& operator=(const WorkerTask&) = delete;

    // Goes on for at most about `micros`; false: over.
    virtual bool step(std::uint32_t micros) = 0;
    // Over, or stopped before: connections and files let go of (on the
    // worker's thread, as all its work).
    virtual void release() = 0;
};

class Worker
{
public:
    enum Slot
    {
        kMod,
        kQuick,
        kSlots
    };

    Worker() = default;
    ~Worker() { close(); }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void open();
    // Everything stopped, and waited for.
    void close();

    bool isFree(Slot slot) const { return !slots_[slot].task; }
    void start(Slot slot, std::unique_ptr<WorkerTask> task);
    // Its task ends as soon as it can: over() then has it.
    void stop(Slot slot);
    // The task, if it is over; `stopped`: before its end.
    std::unique_ptr<WorkerTask> over(Slot slot, bool& stopped);
    // Each turn of the caller's loop (the work itself, without threads).
    void poll();

private:
    enum State
    {
        kIdle,
        kWorking,
        kOver,
    };
    struct Task
    {
        std::unique_ptr<WorkerTask> task;
        std::atomic<int> state{kIdle};
        std::atomic<bool> stop{false};
    };

    bool work(std::uint32_t micros); // whether there was any

    std::array<Task, kSlots> slots_;
    std::atomic<bool> quit_{false};
    bool threaded_ = false;
};

} // namespace engine::launcher
