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

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vita {

namespace {

// The zone: the PSP's largest twice over (the Vita has memory to spare).
constexpr std::size_t kZoneSize = 64u * 1024 * 1024;
// A log in memory is written out once it is this long.
constexpr std::size_t kLogFlushBytes = 16 * 1024;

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

bool VitaSystem::messageBox(const char* text, bool yesNo)
{
    Gxm::instance().init();
    SceMsgDialogUserMessageParam message{};
    message.buttonType = yesNo ? SCE_MSG_DIALOG_BUTTON_TYPE_YESNO : SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    message.msg = reinterpret_cast<const SceChar8*>(text);
    SceMsgDialogParam param;
    sceMsgDialogParamInit(&param);
    param.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &message;
    if (sceMsgDialogInit(&param) < 0)
        return false;
    Gxm::instance().runDialog(
        [] { return sceMsgDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING; });
    SceMsgDialogResult result{};
    sceMsgDialogGetResult(&result);
    sceMsgDialogTerm();
    return result.buttonId == SCE_MSG_DIALOG_BUTTON_ID_YES;
}

void VitaSystem::fatalError(const char* message)
{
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
    flushLog();
    sceKernelExitProcess(0);
    std::abort();
}

int VitaSystem::samplerEntry(unsigned int /*args*/, void* argp)
{
    VitaSystem& self = **static_cast<VitaSystem**>(argp);
    while (!self.samplerStop_) {
        sceKernelDelayThread(200);
        ++platform::profileSamples[platform::profilePhase %
                                   static_cast<int>(platform::Phase::Count)];
    }
    return sceKernelExitDeleteThread(0);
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
