// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaSystem.h"

#include "Gxm.h"

#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/message_dialog.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/system_param.h>

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vita {

namespace {

// The zone: the PSP's largest twice over (the Vita has memory to spare).
constexpr std::size_t kZoneSize = 64u * 1024 * 1024;
// A log in memory is written out once it is this long.
constexpr std::size_t kLogFlushBytes = 16 * 1024;
// The loading wheel's thread: above the game's (the system's default, 160;
// lower comes first), on the third core as the sampler (the game's core
// left alone).
constexpr int kAnimationPriority = 128;
constexpr unsigned kAnimationStack = 64 * 1024;

} // namespace

void VitaSystem::boot()
{
    // The fastest clocks the system lets a game have.
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);

    SceAppUtilInitParam init{};
    SceAppUtilBootParam bootParam{};
    sceAppUtilInit(&init, &bootParam);
    // The system's dialogs in its language, its Enter button theirs.
    SceCommonDialogConfigParam config;
    sceCommonDialogConfigParamInit(&config);
    int value = 0;
    if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &value) >= 0)
        config.language = static_cast<SceSystemParamLang>(value);
    if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &value) >= 0)
        config.enterButtonAssign = static_cast<SceSystemParamEnterButtonAssign>(value);
    sceCommonDialogSetConfigParam(&config);
}

std::uint64_t VitaSystem::microseconds() const
{
    return sceKernelGetProcessTimeWide();
}

void VitaSystem::sleepMicroseconds(std::uint32_t us)
{
    sceKernelDelayThread(us);
}

void* VitaSystem::allocateZone(std::size_t& size)
{
    void* const block = std::malloc(kZoneSize);
    size = block ? kZoneSize : 0;
    return block;
}

void VitaSystem::freeZone(void* zone)
{
    std::free(zone);
}

std::string VitaSystem::ownerName()
{
    char name[SCE_SYSTEM_PARAM_USERNAME_MAXSIZE] = {};
    if (sceAppUtilSystemParamGetString(SCE_SYSTEM_PARAM_ID_USERNAME,
                                       reinterpret_cast<SceChar8*>(name), sizeof name) < 0)
        return {};
    name[sizeof name - 1] = '\0';
    return name;
}

std::vector<std::string> VitaSystem::systemFacts()
{
    return {"model: PS Vita", "clocks: CPU " + std::to_string(scePowerGetArmClockFrequency()) +
                                  " MHz, GPU " + std::to_string(scePowerGetGpuClockFrequency()) +
                                  " MHz"};
}

void VitaSystem::runDialog(const std::function<bool()>& open)
{
    // (As messageBox: the wheel and the dialog both draw with the GPU.)
    void (*const animation)() = animationThread_ >= 0 ? animationFrame_ : nullptr;
    const int periodMs = animationPeriodUs_ / 1000;
    stopAnimation();
    Gxm::instance().init();
    Gxm::instance().runDialog(open);
    if (animation)
        startAnimation(animation, periodMs);
}

bool VitaSystem::messageBox(const char* text, bool yesNo)
{
    // The dialog's frames and the loading wheel's both use the GPU: the
    // wheel stopped meanwhile, turning again after.
    void (*const animation)() = animationThread_ >= 0 ? animationFrame_ : nullptr;
    const int periodMs = animationPeriodUs_ / 1000;
    stopAnimation();
    Gxm::instance().init();
    SceMsgDialogUserMessageParam message{};
    message.buttonType = yesNo ? SCE_MSG_DIALOG_BUTTON_TYPE_YESNO : SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    message.msg = reinterpret_cast<const SceChar8*>(text);
    SceMsgDialogParam param;
    sceMsgDialogParamInit(&param);
    param.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &message;
    SceMsgDialogResult result{};
    if (sceMsgDialogInit(&param) >= 0) {
        Gxm::instance().runDialog(
            [] { return sceMsgDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING; });
        sceMsgDialogGetResult(&result);
        sceMsgDialogTerm();
    }
    if (animation)
        startAnimation(animation, periodMs);
    return result.buttonId == SCE_MSG_DIALOG_BUTTON_ID_YES;
}

void VitaSystem::fatalError(const char* message)
{
    stopAnimation(); // (the dialog has the GPU; not turned again)
    log("fatal: ");
    log(message);
    log("\n");
    logging_ = true; // (a fatal error is always kept)
    flushLog();
    messageBox(message, false);
    sceKernelExitProcess(1);
    std::abort();
}

void VitaSystem::showMessage(const char* message)
{
    log(message);
    log("\n");
    messageBox(message, false);
}

bool VitaSystem::askYesNo(const char* question)
{
    log(question);
    log("\n");
    return messageBox(question, true);
}

void VitaSystem::exit()
{
    stopAnimation();
    flushLog();
    sceKernelExitProcess(0);
    std::abort();
}

int VitaSystem::samplerEntry(unsigned int /*args*/, void* argp)
{
    VitaSystem& self = **static_cast<VitaSystem**>(argp);
    while (!self.samplerStop_) {
        sceKernelDelayThread(200);
        ++platform::profileSamples[platform::profilePhase.load(std::memory_order_relaxed) %
                                   static_cast<int>(platform::Phase::Count)];
    }
    return sceKernelExitDeleteThread(0);
}

int VitaSystem::coreEntry(unsigned int /*args*/, void* argp)
{
    VitaSystem& self = **static_cast<VitaSystem**>(argp);
    for (;;) {
        sceKernelWaitSema(self.coreStart_, 1, nullptr);
        self.coreJob_(self.coreArg_);
        sceKernelSignalSema(self.coreDone_, 1);
    }
}

bool VitaSystem::startOnCore(void (*job)(void*), void* arg)
{
    if (!coreTried_) {
        coreTried_ = true;
        coreStart_ = sceKernelCreateSema("doom_core_start", 0, 0, 1, nullptr);
        coreDone_ = sceKernelCreateSema("doom_core_done", 0, 0, 1, nullptr);
        // (The game's priority: the job is work the game waits on.)
        const SceUID thread =
            coreStart_ >= 0 && coreDone_ >= 0
                ? sceKernelCreateThread("doom_core", coreEntry, 0x10000100, 256 * 1024, 0,
                                        SCE_KERNEL_CPU_MASK_USER_2, nullptr)
                : -1;
        VitaSystem* self = this;
        if (thread >= 0 && sceKernelStartThread(thread, sizeof self, &self) >= 0)
            coreThread_ = thread;
    }
    if (coreThread_ < 0)
        return false;
    coreJob_ = job;
    coreArg_ = arg;
    sceKernelSignalSema(coreStart_, 1); // (the kernel's: what was written is seen there)
    return true;
}

void VitaSystem::finishOnCore()
{
    if (coreThread_ >= 0)
        sceKernelWaitSema(coreDone_, 1, nullptr);
}

void VitaSystem::sample(bool on)
{
    if (on == (samplerThread_ >= 0))
        return;
    if (!on) {
        samplerStop_ = true;
        sceKernelWaitThreadEnd(samplerThread_, nullptr, nullptr);
        samplerThread_ = -1;
        return;
    }
    samplerStop_ = false;
    const SceUID thread = sceKernelCreateThread("doom_sampler", samplerEntry, 0x10000100, 4096, 0,
                                                SCE_KERNEL_CPU_MASK_USER_2, nullptr);
    if (thread < 0)
        return;
    samplerThread_ = thread;
    VitaSystem* self = this;
    sceKernelStartThread(thread, sizeof self, &self);
}

int VitaSystem::animationEntry(unsigned int /*args*/, void* argp)
{
    VitaSystem& self = **static_cast<VitaSystem**>(argp);
    while (!self.animationStop_) {
        const SceUInt64 began = sceKernelGetProcessTimeWide();
        self.animationFrame_();
        const auto spent = static_cast<int>(sceKernelGetProcessTimeWide() - began);
        // (Asleep until the next frame.)
        sceKernelDelayThread(static_cast<SceUInt>(std::max(1000, self.animationPeriodUs_ - spent)));
    }
    return sceKernelExitThread(0);
}

// The frame presents (VitaVideo, Gxm) from this thread while the game's
// loads: the engine draws nothing meanwhile (sys/i_busy), so the GPU's
// context and its ring are the wheel's alone (the game's thread at most
// fills the 3D view's texture pool: memory of its own). The system's
// message boxes, which draw too, stop the wheel first (messageBox); the
// keyboard opens only on screens the player acts on, never while loading.
bool VitaSystem::startAnimation(void (*frame)(), int periodMs)
{
    stopAnimation();
    animationFrame_ = frame;
    animationPeriodUs_ = periodMs * 1000;
    animationStop_ = false;
    const SceUID thread =
        sceKernelCreateThread("doom_animation", animationEntry, kAnimationPriority, kAnimationStack,
                              0, SCE_KERNEL_CPU_MASK_USER_2, nullptr);
    if (thread < 0)
        return false;
    animationThread_ = thread;
    VitaSystem* self = this;
    sceKernelStartThread(thread, sizeof self, &self);
    return true;
}

void VitaSystem::stopAnimation()
{
    if (animationThread_ < 0)
        return;
    animationStop_ = true;
    sceKernelWaitThreadEnd(animationThread_, nullptr, nullptr);
    sceKernelDeleteThread(animationThread_);
    animationThread_ = -1;
}

void VitaSystem::noteActivity()
{
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
}

int VitaSystem::today() const
{
    SceDateTime now{};
    if (sceRtcGetCurrentClockLocalTime(&now) < 0)
        return 0;
    return now.year * 10000 + now.month * 100 + now.day;
}

void VitaSystem::log(const char* message)
{
    sceClibPrintf("%s", message);
    logPending_ += message;
    if (logPending_.size() >= kLogFlushBytes)
        flushLog();
}

void VitaSystem::flushLog()
{
    if (logging_ && !logPending_.empty() && !logFolder_.empty()) {
        // (The folder's parent is the program's: made at start.)
        ::mkdir(logFolder_.c_str(), 0777);
        const std::string path = logFolder_ + "doom.log";
        if (std::FILE* f = std::fopen(path.c_str(), logStarted_ ? "ab" : "wb")) {
            std::fwrite(logPending_.data(), 1, logPending_.size(), f);
            std::fclose(f);
            logStarted_ = true;
        }
    }
    logPending_.clear(); // (not logging: dropped)
}

} // namespace vita
