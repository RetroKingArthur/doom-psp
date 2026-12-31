// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/getmods/worker.h"

#include "platform/Platform.h"

#include <utility>

namespace engine::launcher {

void Worker::open()
{
    if (threaded_)
        return;
    quit_ = false;
    threaded_ = platform::system().startWorker([this]() {
        while (!quit_)
            if (!work(40000))
                platform::system().sleepMicroseconds(10000);
    });
}

void Worker::close()
{
    if (threaded_) {
        quit_ = true;
        platform::system().finishWorker();
        threaded_ = false;
    }
    // (The thread is gone: what it left is this one's.)
    for (Task& t : slots_) {
        if (t.task && t.state == kWorking)
            t.task->release();
        t.task.reset();
        t.state = kIdle;
        t.stop = false;
    }
}

void Worker::start(Slot slot, std::unique_ptr<WorkerTask> task)
{
    Task& t = slots_[slot];
    t.task = std::move(task);
    t.stop = false;
    t.state.store(kWorking, std::memory_order_release);
}

void Worker::stop(Slot slot)
{
    if (slots_[slot].task)
        slots_[slot].stop = true;
}

std::unique_ptr<WorkerTask> Worker::over(Slot slot, bool& stopped)
{
    Task& t = slots_[slot];
    if (t.state.load(std::memory_order_acquire) != kOver)
        return nullptr;
    stopped = t.stop;
    t.state = kIdle;
    return std::move(t.task);
}

void Worker::poll()
{
    if (!threaded_)
        work(15000);
}

bool Worker::work(std::uint32_t micros)
{
    bool any = false;
    // (The quick one first: somebody is looking at where it will show.)
    for (const Slot slot : {kQuick, kMod}) {
        Task& t = slots_[slot];
        if (t.state.load(std::memory_order_acquire) != kWorking)
            continue;
        any = true;
        if (!t.stop && t.task->step(micros))
            continue;
        t.task->release();
        t.state.store(kOver, std::memory_order_release);
    }
    return any;
}

} // namespace engine::launcher
